// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/frame_gen_2x.h>
#include <fluxa/live_state.h>

#include <chiaki/time.h>

#include <QtGlobal>

#include <algorithm>
#include <cstdlib>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace fluxa {

namespace {

int64_t nowUs()
{
	return static_cast<int64_t>(chiaki_time_now_monotonic_us());
}

// Colour matrix of the video. Unlabelled video: HD and up is BT.709, smaller is BT.601.
const int *yuvCoefficients(const AVFrame *f)
{
	int cs;
	switch (f->colorspace) {
	case AVCOL_SPC_BT709:
		cs = SWS_CS_ITU709;
		break;
	case AVCOL_SPC_BT470BG:
	case AVCOL_SPC_SMPTE170M:
		cs = SWS_CS_ITU601;
		break;
	case AVCOL_SPC_BT2020_NCL:
		cs = SWS_CS_BT2020;
		break;
	default:
		cs = f->height >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601;
		break;
	}
	return sws_getCoefficients(cs);
}

int isFullRange(const AVFrame *f)
{
	return f->color_range == AVCOL_RANGE_JPEG ? 1 : 0;
}

constexpr int kGovernorWindow = 60;        // frames judged together (1 second at 60 fps)
constexpr int kGovernorRetryWarmup = 3;    // frames ignored after a retry (GPU pipelines are already warm)
constexpr int64_t kBypassBaseSeconds = 5;  // first switch-off lasts 10 s (5 << 1), then 20, 40, 80 s

} // namespace

FrameGen2x::FrameGen2x(const StreamInfo &info)
	: info(info)
{
	bool ok = false;
	const double threshold = qEnvironmentVariable("FLUXA_SCENECUT").toDouble(&ok);
	if (ok && threshold > 0.0 && threshold <= 1.0)
		LiveState::get().setSceneCutThreshold(threshold);
}

FrameGen2x::~FrameGen2x()
{
	if (held.frame.frame)
		av_frame_free(&held.frame.frame);
	if (sws_in)
		sws_freeContext(sws_in);
	if (sws_out)
		sws_freeContext(sws_out);
}

void FrameGen2x::reset()
{
	if (held.frame.frame)
		av_frame_free(&held.frame.frame);
	held.bgr.clear();
	last_interval = 0.0;
	governor_warmup = kGovernorRetryWarmup;
	governor_window = 0;
	governor_slow = 0;
	bypass_level = 0;
	bypass_until_us = 0;
}

bool FrameGen2x::toSoftware(ChiakiFfmpegFrame &frame)
{
	if (!frame.frame->hw_frames_ctx)
		return true;
	AVFrame *sw = av_frame_alloc();
	if (!sw)
		return false;
	if (av_hwframe_transfer_data(sw, frame.frame, 0) < 0) {
		av_frame_free(&sw);
		return false;
	}
	av_frame_copy_props(sw, frame.frame);
	av_frame_free(&frame.frame);
	frame.frame = sw;
	return true;
}

bool FrameGen2x::supported(const AVFrame *frame) const
{
	return frame->format == AV_PIX_FMT_NV12 || frame->format == AV_PIX_FMT_YUV420P;
}

bool FrameGen2x::toBgr(const AVFrame *frame, std::vector<uint8_t> &bgr)
{
	const int w = frame->width, h = frame->height;
	sws_in = sws_getCachedContext(sws_in, w, h, static_cast<AVPixelFormat>(frame->format),
		w, h, AV_PIX_FMT_BGR24, SWS_BILINEAR, nullptr, nullptr, nullptr);
	if (!sws_in)
		return false;
	sws_setColorspaceDetails(sws_in, yuvCoefficients(frame), isFullRange(frame),
		sws_getCoefficients(SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);
	bgr.resize(static_cast<size_t>(w) * h * 3);
	uint8_t *dst[4] = {bgr.data(), nullptr, nullptr, nullptr};
	int dst_stride[4] = {w * 3, 0, 0, 0};
	return sws_scale(sws_in, frame->data, frame->linesize, 0, h, dst, dst_stride) == h;
}

AVFrame *FrameGen2x::fromBgr(const std::vector<uint8_t> &bgr, const AVFrame *like)
{
	const int w = like->width, h = like->height;
	sws_out = sws_getCachedContext(sws_out, w, h, AV_PIX_FMT_BGR24,
		w, h, static_cast<AVPixelFormat>(like->format), SWS_BILINEAR, nullptr, nullptr, nullptr);
	if (!sws_out)
		return nullptr;
	sws_setColorspaceDetails(sws_out, sws_getCoefficients(SWS_CS_DEFAULT), 1,
		yuvCoefficients(like), isFullRange(like), 0, 1 << 16, 1 << 16);

	AVFrame *f = av_frame_alloc();
	if (!f)
		return nullptr;
	f->format = like->format;
	f->width = w;
	f->height = h;
	if (av_frame_get_buffer(f, 0) < 0) {
		av_frame_free(&f);
		return nullptr;
	}
	av_frame_copy_props(f, like);
	const uint8_t *src[4] = {bgr.data(), nullptr, nullptr, nullptr};
	int src_stride[4] = {w * 3, 0, 0, 0};
	if (sws_scale(sws_out, src, src_stride, 0, h, f->data, f->linesize) != h) {
		av_frame_free(&f);
		return nullptr;
	}
	return f;
}

// Releases the held frame to the display, one frame interval later than it arrived (see header).
void FrameGen2x::emitHeld(std::vector<ChiakiFfmpegFrame> &out)
{
	if (!held.valid())
		return;
	const double interval = last_interval > 0.0 ? last_interval : (info.fps > 0 ? 1.0 / info.fps : 1.0 / 60.0);
	ChiakiFfmpegFrame f = held.frame;
	f.pts += interval;
	out.push_back(f);
	held.frame = ChiakiFfmpegFrame{nullptr, 0.0, 0.0, false};
}

// Brightness histogram from every 4th pixel of every 4th row: cheap (about 0.1 ms at 1080p) and
// good enough to tell "same scene" from "different scene".
void FrameGen2x::lumaHistogram(const AVFrame *frame, Histogram &hist)
{
	hist.fill(0);
	for (int y = 0; y < frame->height; y += 4) {
		const uint8_t *row = frame->data[0] + static_cast<size_t>(y) * frame->linesize[0];
		for (int x = 0; x < frame->width; x += 4)
			++hist[row[x] >> 2];
	}
}

double FrameGen2x::histogramDistance(const Histogram &a, const Histogram &b)
{
	uint64_t diff = 0, total = 0;
	for (size_t i = 0; i < a.size(); i++) {
		diff += a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
		total += a[i];
	}
	return total ? static_cast<double>(diff) / (2.0 * static_cast<double>(total)) : 0.0;
}

// Load governor. Called with how long a full generation step took. If more than half of the last
// 60 steps took longer than the frame interval, generation cannot keep up: switch it off for a
// while (longer each time it fails again).
bool FrameGen2x::noteProcessingTime(int64_t us, double interval_seconds, int64_t now_us)
{
	if (governor_warmup > 0) {
		--governor_warmup;
		return false;
	}
	++governor_window;
	if (static_cast<double>(us) > interval_seconds * 1e6)
		++governor_slow;
	if (governor_window < kGovernorWindow)
		return false;

	const bool overloaded = governor_slow * 2 > governor_window;
	governor_window = 0;
	governor_slow = 0;
	if (!overloaded) {
		bypass_level = 0; // keeping up again: forget earlier failures
		return false;
	}

	bypass_level = (std::min)(bypass_level + 1, 4); // parentheses: Windows headers define a min() macro
	const int64_t wait_s = kBypassBaseSeconds << bypass_level;
	bypass_until_us = now_us + wait_s * 1000000;
	qCWarning(fluxaLog).noquote() << QString("[fluxa] frame generation cannot keep up (more than half of the last %1 frames took longer than %2 ms); switched off for %3 s")
		.arg(kGovernorWindow).arg(interval_seconds * 1000.0, 0, 'f', 1).arg(wait_s);
	return true;
}

void FrameGen2x::process(ChiakiFfmpegFrame frame, std::vector<ChiakiFfmpegFrame> &out, FrameStats &stats)
{
	const int64_t start_us = nowUs();

	// Switched off by the load governor: hand frames on untouched
	if (bypass_until_us) {
		if (start_us < bypass_until_us) {
			// The frame still held from before is dropped, not released: releasing it would put it on
			// the same timestamp as this (unshifted) frame. One dropped frame at the switch-over.
			if (held.valid())
				av_frame_free(&held.frame.frame);
			out.push_back(frame);
			return;
		}
		bypass_until_us = 0;
		governor_warmup = kGovernorRetryWarmup;
		stats.setBypass(false);
		qCInfo(fluxaLog) << "[fluxa] frame generation: trying again";
	}

	// 1. GPU video frame -> CPU memory (if it is not there already)
	int64_t t = nowUs();
	if (!toSoftware(frame)) {
		emitHeld(out);
		out.push_back(frame); // could not download: show the frame as it is, without generation
		return;
	}
	stats.stageTime(Stage::Download, nowUs() - t);

	if (!supported(frame.frame)) {
		if (!logged_unsupported) {
			logged_unsupported = true;
			const char *name = av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame.frame->format));
			qCWarning(fluxaLog) << "[fluxa] frame generation: unsupported pixel format" << (name ? name : "?") << "- passing frames through";
		}
		emitHeld(out);
		out.push_back(frame);
		return;
	}

	// A recovered frame follows packet loss: never interpolate across it.
	if (frame.recovered) {
		emitHeld(out);
		frame.pts += last_interval > 0.0 ? last_interval : 0.0;
		out.push_back(frame);
		return;
	}

	// 2. YUV -> RGB for the model, and the brightness histogram for scene-cut detection
	t = nowUs();
	if (!toBgr(frame.frame, current_bgr)) {
		emitHeld(out);
		out.push_back(frame);
		return;
	}
	stats.stageTime(Stage::ConvertIn, nowUs() - t);
	Histogram current_hist;
	lumaHistogram(frame.frame, current_hist);

	// From here on, "hold the new frame" is the same few lines everywhere
	auto holdCurrent = [&]() {
		held.frame = frame;
		held.bgr.swap(current_bgr);
		held.hist = current_hist;
	};

	// First frame, or the picture size changed: just hold it
	if (!held.valid() || held.frame.frame->width != frame.frame->width || held.frame.frame->height != frame.frame->height) {
		emitHeld(out);
		holdCurrent();
		return;
	}

	const double interval = frame.pts - held.frame.pts;
	const double expected = held.frame.duration > 0.0 ? held.frame.duration : (info.fps > 0 ? 1.0 / info.fps : 1.0 / 60.0);
	if (interval <= 0.0 || interval > 1.6 * expected) {
		// Frames were lost (or time went backwards): no interpolation across the gap
		emitHeld(out);
		holdCurrent();
		return;
	}
	last_interval = interval;

	// Scene cut: the held frame goes out alone; a generated frame would only be a ghost image
	if (histogramDistance(held.hist, current_hist) > LiveState::get().sceneCutThreshold()) {
		stats.sceneCut();
		ChiakiFfmpegFrame a = held.frame;
		a.duration = interval;
		a.pts += interval;
		out.push_back(a);
		held.frame = ChiakiFfmpegFrame{nullptr, 0.0, 0.0, false};
		holdCurrent();
		return;
	}

	// 3. The AI model: picture halfway between held and current
	const int w = frame.frame->width, h = frame.frame->height;
	t = nowUs();
	mid_bgr.resize(static_cast<size_t>(w) * h * 3);
	const bool interpolated = rife.interpolate(held.bgr.data(), current_bgr.data(), w, h, 0.5f, mid_bgr.data());
	stats.stageTime(Stage::Rife, nowUs() - t);

	// 4. RGB -> YUV so the existing renderer can show it
	AVFrame *mid = nullptr;
	if (interpolated) {
		t = nowUs();
		mid = fromBgr(mid_bgr, held.frame.frame);
		stats.stageTime(Stage::ConvertOut, nowUs() - t);
	}

	// Output: the held frame (one interval later than it arrived) and the generated one halfway to the next
	ChiakiFfmpegFrame a = held.frame;
	a.duration = interval / 2.0;
	a.pts += interval;
	out.push_back(a);
	if (mid) {
		ChiakiFfmpegFrame m{mid, held.frame.pts + 1.5 * interval, interval / 2.0, false};
		out.push_back(m);
	}

	held.frame = ChiakiFfmpegFrame{nullptr, 0.0, 0.0, false};
	holdCurrent();

	// Governor: a full generation step is done, did it fit in the frame budget?
	const int64_t end_us = nowUs();
	if (noteProcessingTime(end_us - start_us, interval, end_us))
		stats.setBypass(true);
}

} // namespace fluxa


