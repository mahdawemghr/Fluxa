// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/frame_gen.h>
#include <fluxa/live_state.h>

#include <chiaki/time.h>

#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <cstring>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace fluxa {

namespace {

constexpr size_t kInboxMax = 3;            // real frames waiting for stage A (older ones are dropped)
constexpr size_t kReadyMax = 2;            // prepared frames waiting for stage B
constexpr size_t kTaskMax = 8;             // pictures waiting for stage C
constexpr size_t kPoolMax = 10;            // recycled buffers kept
constexpr int kGovernorWindow = 30;        // generation steps judged together (half a second at 60 fps)
constexpr int kSwsThreads = 4;             // colour conversion is split over this many threads
constexpr double kLateTolerance_us = 1500; // a picture later than this widens the timing buffer
constexpr double kSlowFraction = 0.97;     // a step that takes more than this share of the frame time is "slow"
constexpr double kFitFraction = 0.80;      // the speed check picks the first step that uses at most this share
constexpr double kContentionMargin = 1.10; // real streams share the GPU with decoding and drawing

int64_t nowUs()
{
	return static_cast<int64_t>(chiaki_time_now_monotonic_us());
}

// Colour matrix of the video. Unlabelled video: HD and up is BT.709, smaller is BT.601.
const int *yuvCoefficients(int colorspace, int height)
{
	int cs;
	switch (colorspace) {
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
		cs = height >= 720 ? SWS_CS_ITU709 : SWS_CS_ITU601;
		break;
	}
	return sws_getCoefficients(cs);
}

int isFullRange(int range)
{
	return range == AVCOL_RANGE_JPEG ? 1 : 0;
}

// A converter between two sizes/formats that splits the work over several threads
SwsContext *makeSws(int sw, int sh, AVPixelFormat sf, int dw, int dh, AVPixelFormat df, int flags)
{
	SwsContext *c = sws_alloc_context();
	if (!c)
		return nullptr;
	av_opt_set_int(c, "srcw", sw, 0);
	av_opt_set_int(c, "srch", sh, 0);
	av_opt_set_int(c, "src_format", sf, 0);
	av_opt_set_int(c, "dstw", dw, 0);
	av_opt_set_int(c, "dsth", dh, 0);
	av_opt_set_int(c, "dst_format", df, 0);
	av_opt_set_int(c, "sws_flags", flags, 0);
	av_opt_set_int(c, "threads", kSwsThreads, 0);
	if (sws_init_context(c, nullptr, nullptr) < 0) {
		sws_freeContext(c);
		return nullptr;
	}
	return c;
}

// The AI's input size for a generation height: same shape as the stream, even width
void generationSize(int width, int height, int scale, int &gw, int &gh)
{
	gw = width;
	gh = height;
	if (scale > 0 && height > scale) {
		gh = scale;
		gw = (static_cast<int>(width * static_cast<double>(scale) / height) / 2) * 2;
	}
}

} // namespace

FrameGen::FrameGen(const StreamInfo &info, Sink sink, FrameStats &stats)
	: info(info)
	, sink(std::move(sink))
	, stats(stats)
{
}

FrameGen::~FrameGen()
{
	stopping = true;
	{
		std::lock_guard<std::mutex> l(mutex);
	}
	inbox_cv.notify_all();
	ready_cv.notify_all();
	space_cv.notify_all();
	tasks_cv.notify_all();
	tasks_space_cv.notify_all();
	if (prepare_thread.joinable())
		prepare_thread.join();
	if (generate_thread.joinable())
		generate_thread.join();
	if (deliver_thread.joinable())
		deliver_thread.join();
	for (Item &i : inbox)
		freeItem(i);
	for (Item &i : ready)
		freeItem(i);
	for (Task &t : tasks)
		freeTask(t);
	freeItem(held);
	if (sws_in)
		sws_freeContext(sws_in);
	if (sws_out)
		sws_freeContext(sws_out);
}

// How long one generated picture takes on this GPU, at the stream's size and at the two smaller ones
FrameGen::Speed FrameGen::measureSpeed(RifeInterpolator &rife, int width, int height)
{
	auto run = [&rife](int w, int h) {
		std::vector<uint8_t> a(static_cast<size_t>(w) * h * 3), b(a.size()), out(a.size());
		for (int y = 0; y < h; y++)
			for (int x = 0; x < w; x++)
				for (int c = 0; c < 3; c++) {
					const size_t i = (static_cast<size_t>(y) * w + x) * 3 + c;
					a[i] = static_cast<uint8_t>((x * 7 + y * 3 + c * 50) ^ ((x >> 3) * 13));
					b[i] = static_cast<uint8_t>(((x + 8) * 7 + y * 3 + c * 50) ^ (((x + 8) >> 3) * 13));
				}
		rife.interpolate(a.data(), b.data(), w, h, 0.5f, out.data()); // first call: pipelines warm up
		const int runs = 5;
		const int64_t t0 = nowUs();
		for (int i = 0; i < runs; i++)
			rife.interpolate(a.data(), b.data(), w, h, 0.5f, out.data());
		return static_cast<double>(nowUs() - t0) / 1000.0 / runs;
	};
	Speed s;
	int w, h;
	s.native_ms = run(width, height);
	generationSize(width, height, 720, w, h);
	s.ms720 = (h == height) ? s.native_ms : run(w, h);
	generationSize(width, height, 540, w, h);
	s.ms540 = (h == height) ? s.native_ms : run(w, h);
	return s;
}

bool FrameGen::init(const std::wstring &model_dir)
{
	if (!rife.init(model_dir))
		return false;

	// Measure this GPU once (about 0.2 s) so the ladder can start at a step that fits
	LiveState &live = LiveState::get();
	if (live.rifeMsNative() <= 0.0) {
		const int w = info.width > 0 ? info.width : 1920, h = info.height > 0 ? info.height : 1080;
		const Speed s = measureSpeed(rife, w, h);
		live.setRifeBenchmark(s.native_ms, s.ms720, s.ms540);
		qCInfo(fluxaLog).noquote() << QString("[fluxa] this GPU makes a picture in %1 ms at %2x%3, %4 ms at 720p, %5 ms at 540p")
			.arg(s.native_ms, 0, 'f', 1).arg(w).arg(h).arg(s.ms720, 0, 'f', 1).arg(s.ms540, 0, 'f', 1);
	}

	// Pick the starting step now, so the very first frames are already prepared at the right size
	updateRequest(info.fps > 0 ? 1.0 / info.fps : 1.0 / 60.0);

	prepare_thread = std::thread([this]() { prepareLoop(); });
	generate_thread = std::thread([this]() { generateLoop(); });
	deliver_thread = std::thread([this]() { deliverLoop(); });
	return true;
}

void FrameGen::freeItem(Item &item)
{
	if (item.frame.frame)
		av_frame_free(&item.frame.frame);
}

void FrameGen::freeTask(Task &task)
{
	if (task.frame)
		av_frame_free(&task.frame);
}

std::vector<uint8_t> FrameGen::takeBuffer(size_t size)
{
	std::vector<uint8_t> buffer;
	{
		std::lock_guard<std::mutex> l(pool_mutex);
		if (!pool.empty()) {
			buffer = std::move(pool.back());
			pool.pop_back();
		}
	}
	buffer.resize(size); // already the right size for a recycled buffer: no work
	return buffer;
}

void FrameGen::giveBuffer(std::vector<uint8_t> &&buffer)
{
	if (buffer.empty())
		return;
	std::lock_guard<std::mutex> l(pool_mutex);
	if (pool.size() < kPoolMax)
		pool.push_back(std::move(buffer));
}

// ---------- queues ----------

void FrameGen::submit(ChiakiFfmpegFrame frame, int32_t frames_lost)
{
	Item item;
	item.frame = frame;
	item.lost = frames_lost;
	item.epoch = epoch.load();
	{
		std::lock_guard<std::mutex> l(mutex);
		if (inbox.size() >= kInboxMax) {
			// The pipeline is behind: drop the oldest waiting frame. The frame after it now follows a gap.
			const int32_t carry = inbox.front().lost + 1;
			freeItem(inbox.front());
			inbox.pop_front();
			++input_drops;
			stats.dropped(1);
			inbox.front().dropped_before = true;
			inbox.front().lost += carry;
		}
		inbox.push_back(std::move(item));
	}
	inbox_cv.notify_one();
}

void FrameGen::reset()
{
	std::lock_guard<std::mutex> l(mutex);
	++epoch;
	for (Item &i : inbox)
		freeItem(i);
	inbox.clear();
	for (Item &i : ready)
		freeItem(i);
	ready.clear();
	for (Task &t : tasks)
		freeTask(t);
	tasks.clear();
	input_drops = 0;
	space_cv.notify_all();
	tasks_space_cv.notify_all();
}

bool FrameGen::idle() const
{
	std::lock_guard<std::mutex> l(mutex);
	return inbox.empty() && ready.empty() && tasks.empty() && !prepare_busy && !generate_busy && !deliver_busy;
}

bool FrameGen::popInbox(Item &out)
{
	std::unique_lock<std::mutex> l(mutex);
	inbox_cv.wait(l, [this]() { return stopping.load() || !inbox.empty(); });
	if (stopping)
		return false;
	out = std::move(inbox.front());
	inbox.pop_front();
	prepare_busy = true;
	return true;
}

bool FrameGen::pushReady(Item &&item)
{
	std::unique_lock<std::mutex> l(mutex);
	space_cv.wait(l, [this]() { return stopping.load() || ready.size() < kReadyMax; });
	if (stopping) {
		freeItem(item);
		prepare_busy = false;
		return false;
	}
	if (item.epoch != epoch.load()) { // a reset happened while it was being prepared
		freeItem(item);
		prepare_busy = false;
		return true;
	}
	ready.push_back(std::move(item));
	prepare_busy = false;
	ready_cv.notify_one();
	return true;
}

bool FrameGen::popReady(Item &out)
{
	std::unique_lock<std::mutex> l(mutex);
	ready_cv.wait(l, [this]() { return stopping.load() || !ready.empty(); });
	if (stopping)
		return false;
	out = std::move(ready.front());
	ready.pop_front();
	generate_busy = true;
	space_cv.notify_one();
	return true;
}

bool FrameGen::pushTask(Task &&task)
{
	std::unique_lock<std::mutex> l(mutex);
	tasks_space_cv.wait(l, [this]() { return stopping.load() || tasks.size() < kTaskMax; });
	if (stopping) {
		freeTask(task);
		return false;
	}
	if (task.epoch != epoch.load()) { // a reset happened meanwhile
		freeTask(task);
		return true;
	}
	tasks.push_back(std::move(task));
	tasks_cv.notify_one();
	return true;
}

bool FrameGen::popTask(Task &out)
{
	std::unique_lock<std::mutex> l(mutex);
	tasks_cv.wait(l, [this]() { return stopping.load() || !tasks.empty(); });
	if (stopping)
		return false;
	out = std::move(tasks.front());
	tasks.pop_front();
	deliver_busy = true;
	tasks_space_cv.notify_one();
	return true;
}

// ---------- stage A: prepare ----------

void FrameGen::prepareLoop()
{
	for (;;) {
		Item item;
		if (!popInbox(item))
			return;
		if (item.epoch != epoch.load()) {
			freeItem(item);
			std::lock_guard<std::mutex> l(mutex);
			prepare_busy = false;
			continue;
		}
		prepare(item);
		if (!pushReady(std::move(item)))
			return;
	}
}

bool FrameGen::toSoftware(ChiakiFfmpegFrame &frame)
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

bool FrameGen::supported(const AVFrame *frame) const
{
	return frame->format == AV_PIX_FMT_NV12 || frame->format == AV_PIX_FMT_YUV420P;
}

bool FrameGen::toBgr(const AVFrame *frame, int gen_w, int gen_h, std::vector<uint8_t> &bgr)
{
	const int key[5] = {frame->width, frame->height, frame->format, gen_w, gen_h};
	if (!sws_in || std::memcmp(key, sws_in_key, sizeof(key)) != 0) {
		if (sws_in)
			sws_freeContext(sws_in);
		const bool scaling = gen_w != frame->width || gen_h != frame->height;
		sws_in = makeSws(frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
			gen_w, gen_h, AV_PIX_FMT_BGR24, scaling ? SWS_AREA : SWS_BILINEAR);
		std::memcpy(sws_in_key, key, sizeof(key));
	}
	if (!sws_in)
		return false;
	sws_setColorspaceDetails(sws_in, yuvCoefficients(frame->colorspace, frame->height), isFullRange(frame->color_range),
		sws_getCoefficients(SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);
	bgr.resize(static_cast<size_t>(gen_w) * gen_h * 3);
	uint8_t *dst[4] = {bgr.data(), nullptr, nullptr, nullptr};
	int dst_stride[4] = {gen_w * 3, 0, 0, 0};
	return sws_scale(sws_in, frame->data, frame->linesize, 0, frame->height, dst, dst_stride) == gen_h;
}

// Brightness histogram from every 4th pixel of every 4th row: cheap and good enough to tell
// "same scene" from "different scene".
void FrameGen::lumaHistogram(const AVFrame *frame, Histogram &hist)
{
	hist.fill(0);
	for (int y = 0; y < frame->height; y += 4) {
		const uint8_t *row = frame->data[0] + static_cast<size_t>(y) * frame->linesize[0];
		for (int x = 0; x < frame->width; x += 4)
			++hist[row[x] >> 2];
	}
}

double FrameGen::histogramDistance(const Histogram &a, const Histogram &b)
{
	uint64_t diff = 0, total = 0;
	for (size_t i = 0; i < a.size(); i++) {
		diff += a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
		total += a[i];
	}
	return total ? static_cast<double>(diff) / (2.0 * static_cast<double>(total)) : 0.0;
}

void FrameGen::prepare(Item &item)
{
	// Stepped all the way down: hand the frame on untouched (still a hardware frame, no copy at all)
	if (bypass.load()) {
		item.kind = Item::Kind::Pass;
		return;
	}

	int64_t t = nowUs();
	if (!toSoftware(item.frame)) {
		item.kind = Item::Kind::Pass; // could not download: show it as it is
		return;
	}
	stats.stageTime(Stage::Download, nowUs() - t);

	const AVFrame *f = item.frame.frame;
	if (!supported(f)) {
		if (!logged_unsupported) {
			logged_unsupported = true;
			const char *name = av_get_pix_fmt_name(static_cast<AVPixelFormat>(f->format));
			qCWarning(fluxaLog) << "[fluxa] frame generation: unsupported pixel format" << (name ? name : "?") << "- passing frames through";
		}
		item.kind = Item::Kind::Pass;
		return;
	}

	Props &p = item.props;
	p.format = f->format;
	p.width = f->width;
	p.height = f->height;
	p.range = f->color_range;
	p.colorspace = f->colorspace;
	p.primaries = f->color_primaries;
	p.trc = f->color_trc;
	p.chroma = f->chroma_location;
	p.sar_num = f->sample_aspect_ratio.num;
	p.sar_den = f->sample_aspect_ratio.den ? f->sample_aspect_ratio.den : 1;

	// A recovered frame follows packet loss: never interpolate across it
	if (item.frame.recovered) {
		item.kind = Item::Kind::Recovered;
		return;
	}

	int gw, gh;
	generationSize(f->width, f->height, gen_height.load(), gw, gh);

	t = nowUs();
	item.bgr = takeBuffer(static_cast<size_t>(gw) * gh * 3);
	if (!toBgr(f, gw, gh, item.bgr)) {
		giveBuffer(std::move(item.bgr));
		item.kind = Item::Kind::Pass;
		return;
	}
	lumaHistogram(f, item.hist);
	item.gen_w = gw;
	item.gen_h = gh;
	stats.stageTime(Stage::ConvertIn, nowUs() - t);
}

// ---------- stage B: generate ----------

void FrameGen::generateLoop()
{
	for (;;) {
		Item item;
		if (!popReady(item))
			return;
		if (item.epoch != epoch.load()) {
			giveBuffer(std::move(item.bgr));
			freeItem(item);
		} else {
			handle(std::move(item));
			stats.reportIfDue(nowUs()); // after every frame, so the line also appears during cuts and pass-through
		}
		std::lock_guard<std::mutex> l(mutex);
		generate_busy = false;
	}
}

void FrameGen::queueFrame(AVFrame *frame, double base_pts, double duration, bool recovered, int32_t lost, bool track, double interval_hint, uint64_t item_epoch)
{
	Task t;
	t.kind = Task::Kind::Frame;
	t.frame = frame;
	t.base_pts = base_pts;
	t.duration = duration;
	t.recovered = recovered;
	t.lost = lost;
	t.track = track;
	t.interval_hint = interval_hint;
	t.epoch = item_epoch;
	pushTask(std::move(t));
}

void FrameGen::replaceHeld(Item &&cur)
{
	giveBuffer(std::move(held.bgr));
	freeItem(held);
	held = std::move(cur);
}

void FrameGen::emitHeld(double interval, double duration)
{
	if (!held.frame.frame)
		return;
	AVFrame *f = held.frame.frame;
	held.frame.frame = nullptr; // ownership moves to the task
	queueFrame(f, held.frame.pts + interval, duration, held.frame.recovered, held.lost, true, interval, held.epoch);
}

void FrameGen::emitPass(Item &item)
{
	const bool shifted = !bypass.load();
	const double expected = info.fps > 0 ? 1.0 / info.fps : 1.0 / 60.0;
	const double shift = shifted ? (last_interval > 0.0 ? last_interval : expected) : 0.0;
	AVFrame *f = item.frame.frame;
	item.frame.frame = nullptr;
	queueFrame(f, item.frame.pts + shift, item.frame.duration, item.frame.recovered, item.lost, shifted, last_interval > 0.0 ? last_interval : expected, item.epoch);
}

void FrameGen::resetState()
{
	giveBuffer(std::move(held.bgr));
	freeItem(held);
	held = Item();
	last_interval = 0.0;
	interval_ema = 0.0;
	governor_warmup = 10;
	governor_window = 0;
	governor_slow = 0;
	governor_busy_sum_us = 0;
	input_drops = 0;
	bypass = false;
	bypass_level = 0;
	stats.setBypass(false);
	ladder_for_multiplier = -1; // rebuild the ladder
}

// ---------- stage C: deliver ----------

void FrameGen::deliverLoop()
{
	for (;;) {
		Task task;
		if (!popTask(task))
			return;
		if (task.epoch != epoch.load()) {
			freeTask(task);
			giveBuffer(std::move(task.bgr));
		} else {
			if (task.epoch != c_epoch) { // frame generation was switched off and on: new clock
				c_epoch = task.epoch;
				anchor_set = false;
				extra = 0.0;
				last_out_pts = -1.0;
			}
			AVFrame *frame = task.frame;
			if (task.kind == Task::Kind::Mid) {
				const int64_t t0 = nowUs();
				frame = fromBgr(task.bgr, task.gen_w, task.gen_h, task.props);
				stats.stageTime(Stage::ConvertOut, nowUs() - t0);
				giveBuffer(std::move(task.bgr));
			}
			if (frame)
				deliver(frame, task);
		}
		std::lock_guard<std::mutex> l(mutex);
		deliver_busy = false;
	}
}

AVFrame *FrameGen::fromBgr(const std::vector<uint8_t> &bgr, int gen_w, int gen_h, const Props &like)
{
	const int key[5] = {gen_w, gen_h, like.format, like.width, like.height};
	if (!sws_out || std::memcmp(key, sws_out_key, sizeof(key)) != 0) {
		if (sws_out)
			sws_freeContext(sws_out);
		const bool scaling = gen_w != like.width || gen_h != like.height;
		sws_out = makeSws(gen_w, gen_h, AV_PIX_FMT_BGR24, like.width, like.height,
			static_cast<AVPixelFormat>(like.format), scaling ? SWS_BICUBIC : SWS_BILINEAR);
		std::memcpy(sws_out_key, key, sizeof(key));
	}
	if (!sws_out)
		return nullptr;
	sws_setColorspaceDetails(sws_out, sws_getCoefficients(SWS_CS_DEFAULT), 1,
		yuvCoefficients(like.colorspace, like.height), isFullRange(like.range), 0, 1 << 16, 1 << 16);

	AVFrame *f = av_frame_alloc();
	if (!f)
		return nullptr;
	f->format = like.format;
	f->width = like.width;
	f->height = like.height;
	if (av_frame_get_buffer(f, 0) < 0) {
		av_frame_free(&f);
		return nullptr;
	}
	f->color_range = static_cast<AVColorRange>(like.range);
	f->colorspace = static_cast<AVColorSpace>(like.colorspace);
	f->color_primaries = static_cast<AVColorPrimaries>(like.primaries);
	f->color_trc = static_cast<AVColorTransferCharacteristic>(like.trc);
	f->chroma_location = static_cast<AVChromaLocation>(like.chroma);
	f->sample_aspect_ratio.num = like.sar_num;
	f->sample_aspect_ratio.den = like.sar_den;
	const uint8_t *src[4] = {bgr.data(), nullptr, nullptr, nullptr};
	int src_stride[4] = {gen_w * 3, 0, 0, 0};
	if (sws_scale(sws_out, src, src_stride, 0, gen_h, f->data, f->linesize) != like.height) {
		av_frame_free(&f);
		return nullptr;
	}
	return f;
}

// Hands one picture on. `track` is false for pass-through frames while the governor has stepped all
// the way down: they keep their own timestamps and do not take part in the timing buffer.
void FrameGen::deliver(AVFrame *frame, const Task &task)
{
	double pts = task.base_pts + (task.track ? extra : 0.0);
	if (task.track) {
		// The first picture defines the clock. A later picture that is ready after its due time (by this
		// clock) would reach the renderer late, so the timeline is moved later by that amount, once and
		// for all: a jitter buffer that sizes itself from what really happens.
		const int64_t now = nowUs();
		if (!anchor_set) {
			anchor_set = true;
			anchor_deliver_us = now;
			anchor_pts = pts;
		} else {
			const double due_us = static_cast<double>(anchor_deliver_us) + (pts - anchor_pts) * 1e6;
			const double late_us = static_cast<double>(now) - due_us;
			const double cap = 4.0 * (task.interval_hint > 0.0 ? task.interval_hint : 1.0 / 30.0);
			if (late_us > kLateTolerance_us && extra < cap) {
				const double add = (std::min)(late_us / 1e6, cap - extra);
				extra += add;
				pts += add;
			}
		}
	}
	if (pts <= last_out_pts)
		pts = last_out_pts + 1e-6; // timestamps must keep increasing
	last_out_pts = pts;

	stats.framesOut(1);
	ChiakiFfmpegFrame out{frame, pts, task.duration, task.recovered};
	sink(out, task.lost);
}

// ---------- ladder and governor ----------

int FrameGen::pickMultiplier(double interval) const
{
	const int request = LiveState::get().multiplierRequest();
	if (request >= 2)
		return request;
	// Auto: fill the refresh rate of the screen. A little tolerance, so 120 Hz gets 2x but 144 Hz gets 3x.
	const double in_fps = interval > 0.0 ? 1.0 / interval : (info.fps > 0 ? info.fps : 60.0);
	int target = LiveState::get().targetRefreshHz();
	if (target <= 0)
		target = 120;
	return std::clamp(static_cast<int>(std::ceil(target / in_fps - 0.25)), 2, 4);
}

// How long stage B needs per real frame at a given step, from the measured speed of this GPU
double FrameGen::estimateBusyMs(const Level &level) const
{
	LiveState &live = LiveState::get();
	const double native = live.rifeMsNative();
	if (native <= 0.0)
		return 0.0; // not measured
	double ms720 = live.rifeMs720() > 0.0 ? live.rifeMs720() : native * 0.5;
	double ms540 = live.rifeMs540() > 0.0 ? live.rifeMs540() : native * 0.3;
	const double rife_ms = level.scale == 0 ? native : (level.scale >= 720 ? ms720 : ms540);
	return (level.multiplier - 1) * rife_ms * kContentionMargin + 0.5;
}

void FrameGen::buildLadder(int multiplier, int min_quality, double interval)
{
	static const int scales[3] = {0, 720, 540};
	levels.clear();
	for (int n = multiplier; n >= 2; --n)
		for (int q = min_quality; q < 3; ++q)
			levels.push_back({n, scales[q]});
	level_index = 0;
	// With a measured GPU speed, start at the first step that should fit instead of finding out by stuttering
	if (LiveState::get().rifeMsNative() > 0.0 && interval > 0.0) {
		level_index = static_cast<int>(levels.size()) - 1;
		for (size_t i = 0; i < levels.size(); ++i) {
			if (estimateBusyMs(levels[i]) <= kFitFraction * interval * 1000.0) {
				level_index = static_cast<int>(i);
				break;
			}
		}
	}
	gen_height = levels[level_index].scale;
	ladder_for_multiplier = multiplier;
	ladder_min_quality = min_quality;
}

static const char *scaleName(int scale)
{
	return scale == 0 ? "best" : (scale >= 720 ? "fast (720p)" : "turbo (540p)");
}

void FrameGen::updateRequest(double interval)
{
	const int multiplier = pickMultiplier(interval);
	const int min_quality = LiveState::get().qualityRequest();
	if (levels.empty() || multiplier != ladder_for_multiplier || min_quality != ladder_min_quality) {
		buildLadder(multiplier, min_quality, interval);
		qCInfo(fluxaLog).noquote() << QString("[fluxa] frame generation: %1x%2 requested, starting at %3x %4")
			.arg(multiplier).arg(LiveState::get().multiplierRequest() == 0 ? " (auto)" : "")
			.arg(levels[level_index].multiplier).arg(scaleName(levels[level_index].scale));
	}
}

void FrameGen::governor(int64_t busy_us, double interval, int64_t now_us)
{
	const double budget_us = interval * 1e6;
	const bool dropped = input_drops.exchange(0) > 0;
	if (governor_warmup > 0) {
		--governor_warmup;
		return;
	}
	++governor_window;
	governor_busy_sum_us += busy_us;
	if (dropped || static_cast<double>(busy_us) > kSlowFraction * budget_us)
		++governor_slow;
	if (governor_window < kGovernorWindow)
		return;

	const bool overloaded = governor_slow * 2 > governor_window;
	const double avg_us = static_cast<double>(governor_busy_sum_us) / governor_window;
	const int slow = governor_slow;
	governor_window = 0;
	governor_slow = 0;
	governor_busy_sum_us = 0;

	if (overloaded) {
		// A step up that fails soon after makes the next attempt wait longer
		if (now_us - last_step_up_us < 20 * 1000000)
			step_up_wait_us = (std::min<int64_t>)(step_up_wait_us * 2, 120 * 1000000);
		next_step_up_us = now_us + step_up_wait_us;
		governor_warmup = 5;
		if (level_index + 1 < static_cast<int>(levels.size())) {
			++level_index;
			gen_height = levels[level_index].scale;
			qCWarning(fluxaLog).noquote() << QString("[fluxa] frame generation cannot keep up (%1 of the last %2 frames too slow): stepping down to %3x %4")
				.arg(slow).arg(kGovernorWindow).arg(levels[level_index].multiplier).arg(scaleName(levels[level_index].scale));
		} else {
			bypass_level = (std::min)(bypass_level + 1, 4);
			const int64_t wait_s = static_cast<int64_t>(5) << bypass_level;
			bypass_until_us = now_us + wait_s * 1000000;
			bypass = true;
			stats.setBypass(true);
			qCWarning(fluxaLog).noquote() << QString("[fluxa] frame generation cannot keep up even at the lowest step; switched off for %1 s").arg(wait_s);
		}
		return;
	}

	bypass_level = 0;
	// Plenty of room for a while: try the next better step
	const bool next_fits = level_index > 0 && (LiveState::get().rifeMsNative() <= 0.0 || estimateBusyMs(levels[level_index - 1]) <= kFitFraction * budget_us / 1000.0);
	if (slow == 0 && avg_us < 0.55 * budget_us && next_fits && now_us >= next_step_up_us) {
		--level_index;
		gen_height = levels[level_index].scale;
		last_step_up_us = now_us;
		next_step_up_us = now_us + step_up_wait_us;
		governor_warmup = 5;
		qCInfo(fluxaLog).noquote() << QString("[fluxa] frame generation has room: stepping up to %1x %2")
			.arg(levels[level_index].multiplier).arg(scaleName(levels[level_index].scale));
	}
}

void FrameGen::publish(int64_t busy_us, double interval)
{
	const int load = interval > 0.0 ? static_cast<int>(std::lround(100.0 * (static_cast<double>(busy_us) / 1e6) / interval)) : 0;
	last_published_load = (last_published_load * 3 + load) / 4; // smoothed
	const Level &level = levels[level_index];
	LiveState::get().publishGeneration(level.multiplier, level.scale, last_published_load);
	stats.setDescription(QString("%1x %2 load=%3%").arg(level.multiplier).arg(level.scale == 0 ? "best" : (level.scale >= 720 ? "fast" : "turbo")).arg(last_published_load));
}

// ---------- the per-frame decision ----------

// Makes the N-1 pictures between `held` and `cur`, in order, and queues each as soon as it is ready
void FrameGen::generateBetween(const Item &cur, int multiplier, double interval)
{
	const int w = cur.gen_w, h = cur.gen_h;
	for (int k = 1; k < multiplier; ++k) {
		const float t = static_cast<float>(k) / static_cast<float>(multiplier);
		Task task;
		task.kind = Task::Kind::Mid;
		task.bgr = takeBuffer(static_cast<size_t>(w) * h * 3);
		const int64_t t0 = nowUs();
		const bool ok = rife.interpolate(held.bgr.data(), cur.bgr.data(), w, h, t, task.bgr.data());
		stats.stageTime(Stage::Rife, nowUs() - t0);
		if (!ok) {
			giveBuffer(std::move(task.bgr));
			continue;
		}
		task.gen_w = w;
		task.gen_h = h;
		task.props = held.props;
		task.base_pts = held.frame.pts + interval + (interval * k) / multiplier;
		task.duration = interval / multiplier;
		task.interval_hint = interval;
		task.epoch = cur.epoch;
		pushTask(std::move(task));
	}
}

void FrameGen::handle(Item &&cur)
{
	const int64_t t_start = nowUs();
	if (cur.epoch != b_epoch) { // frame generation was switched off and on: start clean
		resetState();
		b_epoch = cur.epoch;
	}

	// Coming back from the governor's full stop
	if (bypass.load() && t_start >= bypass_until_us) {
		bypass = false;
		stats.setBypass(false);
		level_index = (std::max)(0, static_cast<int>(levels.size()) - 1);
		if (!levels.empty())
			gen_height = levels[level_index].scale;
		governor_warmup = 10;
		governor_window = 0;
		governor_slow = 0;
		qCInfo(fluxaLog) << "[fluxa] frame generation: trying again";
	}

	const double expected = info.fps > 0 ? 1.0 / info.fps : 1.0 / 60.0;

	// Passed through untouched (bypass, unsupported format, download failure) or after packet loss
	if (cur.kind != Item::Kind::Normal) {
		if (!bypass.load())
			emitHeld(last_interval > 0.0 ? last_interval : expected, last_interval > 0.0 ? last_interval : expected);
		// (in bypass the held frame is dropped: releasing it now would collide with the unshifted timestamps)
		giveBuffer(std::move(held.bgr));
		freeItem(held);
		held = Item();
		emitPass(cur);
		return;
	}

	if (!held.frame.frame) { // first frame: hold it
		replaceHeld(std::move(cur));
		return;
	}

	const double interval = cur.frame.pts - held.frame.pts;
	const double held_expected = held.frame.duration > 0.0 ? held.frame.duration : expected;
	const bool size_changed = cur.gen_w != held.gen_w || cur.gen_h != held.gen_h;
	if (cur.dropped_before || interval <= 0.0 || interval > 1.6 * held_expected || size_changed) {
		// Frames were lost, time went backwards or the size changed: no interpolation across it
		const double shift = last_interval > 0.0 ? last_interval : held_expected;
		emitHeld(shift, shift);
		replaceHeld(std::move(cur));
		return;
	}
	last_interval = interval;
	interval_ema = interval_ema > 0.0 ? interval_ema * 0.9 + interval * 0.1 : interval;

	updateRequest(interval_ema);

	// Scene cut: the held frame goes out alone; an in-between picture would only be a ghost image
	if (histogramDistance(held.hist, cur.hist) > LiveState::get().sceneCutThreshold()) {
		stats.sceneCut();
		emitHeld(interval, interval);
		replaceHeld(std::move(cur));
		return;
	}

	const int multiplier = levels[level_index].multiplier;
	emitHeld(interval, interval / multiplier);          // the held frame first: it is the one that is due
	generateBetween(cur, multiplier, interval);
	replaceHeld(std::move(cur));

	const int64_t busy_us = nowUs() - t_start;
	stats.processingTime(busy_us);
	publish(busy_us, interval);
	governor(busy_us, interval, nowUs());
}

} // namespace fluxa
