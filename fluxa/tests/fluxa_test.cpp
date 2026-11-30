// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
//
// Offline tests for Fluxa (no PS5 needed). Fake 1080p NV12 frames go through the real pipeline and the
// real GPU. Covers: frame generation (order, timestamps, multipliers, fast quality, cuts, gaps, loss,
// reset, dropping, the live toggle), a simulated 60 fps stream for each setting (the real speed
// check), the self-adjusting governor, settings and profile storage, and the network recommendation.
//
// Build:  cmake --build build --target fluxa-framegen-test
// Run:    <folder with the app's DLLs>\fluxa-framegen-test.exe <path to models\rife-v4.6>
// Other:  FLUXA_HW_TEST=1  times the GPU->CPU copy of a real video frame
//         FLUXA_NET_TEST_ADDRESS=<ip>  runs the network test against that address and exits
//         FLUXA_SPEED_TEST=1  runs only the simulated-stream speed checks

#include <fluxa/frame_gen.h>
#include <fluxa/frame_processor.h>
#include <fluxa/gpu_test.h>
#include <fluxa/live_state.h>
#include <fluxa/network_test.h>
#include <fluxa/qml_bridge.h>

#include <QCoreApplication>
#include <QFile>
#include <QStandardPaths>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

using namespace std::chrono;
using fluxa::FrameGen;
using fluxa::FrameStats;
using fluxa::LiveState;

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; printf("FAIL line %d: %s  ", __LINE__, #cond); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const int W = 1920, H = 1080;
static const double T = 1.0 / 60.0;

// ---------- fake pictures ----------

// NV12 picture: a horizontal brightness ramp, shifted sideways by `shift` pixels
static AVFrame *makeFrame(int shift)
{
	AVFrame *f = av_frame_alloc();
	f->format = AV_PIX_FMT_NV12;
	f->width = W;
	f->height = H;
	av_frame_get_buffer(f, 0);
	f->colorspace = AVCOL_SPC_BT709;
	f->color_range = AVCOL_RANGE_MPEG;
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			f->data[0][y * f->linesize[0] + x] = static_cast<uint8_t>(16 + ((x + shift) % W) * 219 / W);
	for (int y = 0; y < H / 2; y++)
		for (int x = 0; x < W; x++)
			f->data[1][y * f->linesize[1] + x] = 128;
	return f;
}

static AVFrame *makeSolid(uint8_t luma)
{
	AVFrame *f = makeFrame(0);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			f->data[0][y * f->linesize[0] + x] = luma;
	return f;
}

static ChiakiFfmpegFrame frameAt(double pts, int shift = 0, bool recovered = false)
{
	return ChiakiFfmpegFrame{makeFrame(shift), pts, T, recovered};
}

// Everything the sink receives
struct Collector
{
	std::mutex m;
	std::vector<ChiakiFfmpegFrame> frames;
	std::vector<int32_t> lost;
	std::vector<steady_clock::time_point> when;

	void add(ChiakiFfmpegFrame f, int32_t l)
	{
		std::lock_guard<std::mutex> g(m);
		frames.push_back(f);
		lost.push_back(l);
		when.push_back(steady_clock::now());
	}
	size_t count()
	{
		std::lock_guard<std::mutex> g(m);
		return frames.size();
	}
	std::vector<ChiakiFfmpegFrame> take()
	{
		std::lock_guard<std::mutex> g(m);
		std::vector<ChiakiFfmpegFrame> out;
		out.swap(frames);
		lost.clear();
		when.clear();
		return out;
	}
};

static void freeAll(std::vector<ChiakiFfmpegFrame> &v)
{
	for (auto &f : v)
		av_frame_free(&f.frame);
	v.clear();
}

// Waits until the pipeline has nothing left to do
static bool settle(FrameGen &gen, int timeout_ms = 5000)
{
	const auto deadline = steady_clock::now() + milliseconds(timeout_ms);
	int quiet = 0;
	while (steady_clock::now() < deadline) {
		quiet = gen.idle() ? quiet + 1 : 0;
		if (quiet >= 3)
			return true;
		std::this_thread::sleep_for(milliseconds(10));
	}
	return false;
}

static void configure(int multiplier, bool fast, int refresh = 0)
{
	LiveState &live = LiveState::get();
	live.setMultiplierRequest(multiplier);
	live.setQualityRequest(fast ? 1 : 0);
	live.setTargetRefreshHz(refresh);
	live.setRifeBenchmark(0.0, 0.0, 0.0); // unknown: the generator measures this GPU itself when it starts
	live.setSceneCutThreshold(0.45);
}

static fluxa::StreamInfo streamInfo()
{
	fluxa::StreamInfo info;
	info.source_name = "test";
	info.width = W;
	info.height = H;
	info.fps = 60;
	return info;
}

// One frame at a time, each fully processed before the next (the correctness checks are about the result, not the speed)
static void feed(FrameGen &gen, ChiakiFfmpegFrame f, int32_t lost = 0)
{
	gen.submit(f, lost);
	settle(gen);
}

static bool strictlyIncreasing(const std::vector<ChiakiFfmpegFrame> &v)
{
	for (size_t i = 1; i < v.size(); i++)
		if (!(v[i].pts > v[i - 1].pts))
			return false;
	return true;
}

// ---------- real-time simulation: a 60 fps stream for `seconds` ----------

struct SimResult
{
	double out_fps = 0, in_fps = 0;
	size_t out_frames = 0, in_frames = 0;
	int multiplier = 0, scale = 0, load = 0;
	bool bypass = false;
	bool increasing = true;
};

static SimResult simulate(const std::wstring &model, int request, bool fast, double seconds, int refresh = 0, double fps = 60.0)
{
	configure(request, fast, refresh);
	LiveState::get().publishGeneration(1, 0, 0);
	Collector col;
	FrameStats stats;
	FrameGen gen(streamInfo(), [&col](ChiakiFfmpegFrame f, int32_t l) { col.add(f, l); }, stats);
	SimResult r;
	if (!gen.init(model)) {
		printf("   (could not start the generator)\n");
		return r;
	}
	// a small pool of source pictures, cloned for each frame (cheap: shared pixel data)
	std::vector<AVFrame *> pool;
	for (int i = 0; i < 6; i++)
		pool.push_back(makeFrame(i * 6));

	const double interval = 1.0 / fps;
	const auto start = steady_clock::now();
	int n = 0;
	steady_clock::time_point measure_from{};
	size_t out_at_measure = 0;
	int in_at_measure = 0;
	while (true) {
		const auto due = start + duration_cast<steady_clock::duration>(duration<double>(n * interval));
		if (duration<double>(due - start).count() >= seconds)
			break;
		std::this_thread::sleep_until(due);
		ChiakiFfmpegFrame f{av_frame_clone(pool[n % pool.size()]), n * interval, interval, false};
		gen.submit(f, 0);
		++n;
		// measure over the second half, after the model and the governor have settled
		if (measure_from == steady_clock::time_point{} && duration<double>(steady_clock::now() - start).count() >= seconds * 0.5) {
			measure_from = steady_clock::now();
			out_at_measure = col.count();
			in_at_measure = n;
		}
	}
	const double measured = duration<double>(steady_clock::now() - measure_from).count();
	r.out_frames = col.count() - out_at_measure;
	r.in_frames = static_cast<size_t>(n - in_at_measure);
	r.out_fps = r.out_frames / measured;
	r.in_fps = r.in_frames / measured;
	r.multiplier = LiveState::get().effectiveMultiplier();
	r.scale = LiveState::get().effectiveScale();
	r.load = LiveState::get().loadPercent();
	r.bypass = gen.inBypass();
	settle(gen);
	std::vector<ChiakiFfmpegFrame> all = col.take();
	r.increasing = strictlyIncreasing(all);
	freeAll(all);
	for (AVFrame *f : pool)
		av_frame_free(&f);
	return r;
}

// ---------- how long does the GPU->CPU copy of a real video frame take ----------

static void measureHardwareDownload()
{
	AVBufferRef *device = nullptr;
	if (av_hwdevice_ctx_create(&device, AV_HWDEVICE_TYPE_VULKAN, nullptr, nullptr, 0) < 0) {
		printf("   (FFmpeg could not create a Vulkan device: download timing skipped)\n");
		return;
	}
	AVBufferRef *frames_ref = av_hwframe_ctx_alloc(device);
	auto *frames = reinterpret_cast<AVHWFramesContext *>(frames_ref->data);
	frames->format = AV_PIX_FMT_VULKAN;
	frames->sw_format = AV_PIX_FMT_NV12;
	frames->width = W;
	frames->height = H;
	if (av_hwframe_ctx_init(frames_ref) < 0) {
		printf("   (could not set up Vulkan frames: download timing skipped)\n");
		av_buffer_unref(&frames_ref);
		av_buffer_unref(&device);
		return;
	}
	AVFrame *hw = av_frame_alloc();
	AVFrame *sw = makeFrame(0);
	if (av_hwframe_get_buffer(frames_ref, hw, 0) < 0 || av_hwframe_transfer_data(hw, sw, 0) < 0) {
		printf("   (could not upload a Vulkan frame: download timing skipped)\n");
	} else {
		std::vector<double> ms;
		for (int i = 0; i < 80; i++) {
			AVFrame *down = av_frame_alloc();
			const auto t0 = steady_clock::now();
			const int rc = av_hwframe_transfer_data(down, hw, 0);
			const auto t1 = steady_clock::now();
			av_frame_free(&down);
			if (rc < 0) {
				printf("   (download failed)\n");
				ms.clear();
				break;
			}
			if (i >= 10)
				ms.push_back(duration<double, std::milli>(t1 - t0).count());
		}
		if (!ms.empty()) {
			double sum = 0, mx = 0;
			for (double v : ms) { sum += v; if (v > mx) mx = v; }
			printf("   GPU -> CPU download of a 1080p NV12 video frame: avg %.2f ms, max %.2f ms\n", sum / ms.size(), mx);
		}
	}
	av_frame_free(&sw);
	av_frame_free(&hw);
	av_buffer_unref(&frames_ref);
	av_buffer_unref(&device);
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc < 2) {
		printf("usage: fluxa-framegen-test <model dir, e.g. ...\\models\\rife-v4.6>\n");
		return 2;
	}
	const QString model_q = QString::fromLocal8Bit(argv[1]);
	const std::wstring model = model_q.toStdWString();

	if (qEnvironmentVariable("FLUXA_HW_TEST") == QLatin1String("1")) {
		measureHardwareDownload();
		return 0;
	}

	const QString net_address = qEnvironmentVariable("FLUXA_NET_TEST_ADDRESS");
	if (!net_address.isEmpty()) {
		const fluxa::NetworkReport r = fluxa::measureNetwork(net_address);
		const fluxa::Recommendation rec = fluxa::recommend(r);
		printf("network test of %s\n  ok=%d %s\n  this PC reaches it through: %s (%s, %.0f Mbps)\n  probes: %d sent, %d answered, loss %.1f%%\n  latency: avg %.2f ms, min %.2f, max %.2f, jitter %.2f ms\n  path speed: %s\n  recommendation: resolution %d, %d fps, %d Mbps\n  %s\n",
			qPrintable(net_address), r.ok, qPrintable(r.error), qPrintable(r.adapterName), r.wireless ? "Wi-Fi" : "cable", r.linkMbps,
			r.sent, r.received, r.lossPercent, r.avgMs, r.minMs, r.maxMs, r.jitterMs,
			r.capacityKnown ? qPrintable(QString("about %1 Mbps").arg(r.capacityMbps, 0, 'f', 0)) : (r.reliable ? "too fast to measure" : "not measured (console too slow to answer)"),
			rec.resolution, rec.fps, rec.bitrateMbps, qPrintable(rec.reason));
		return 0;
	}

	const bool speed_only = qEnvironmentVariable("FLUXA_SPEED_TEST") == QLatin1String("1");

	if (!speed_only) {
		FrameStats stats;

		// --- multipliers 2, 3 and 4: the held frame plus N-1 pictures per real frame, in order
		for (int n : {2, 3, 4}) {
			printf("multiplier %dx...\n", n);
			configure(n, false);
			Collector col;
			FrameGen gen(streamInfo(), [&col](ChiakiFfmpegFrame f, int32_t l) { col.add(f, l); }, stats);
			if (!gen.init(model)) { printf("FAIL: could not start RIFE (model dir or GPU)\n"); return 2; }
			for (int k = 0; k < 5; k++)
				feed(gen, frameAt(k * T, k * 16), 0);
			CHECK(settle(gen), "pipeline did not settle");
			std::vector<ChiakiFfmpegFrame> out = col.take();
			CHECK(static_cast<int>(out.size()) == 4 * n, "%dx: expected %d pictures, got %zu", n, 4 * n, out.size());
			CHECK(strictlyIncreasing(out), "%dx: timestamps must increase", n);
			if (out.size() >= 2) {
				CHECK(std::fabs(out[0].duration - T / n) < 1e-9, "%dx: duration %.6f", n, out[0].duration);
				CHECK(out[0].pts >= 1 * T - 1e-9, "%dx: first picture must be at least one interval later, got %.6f", n, out[0].pts);
				CHECK(out[1].frame->width == W && out[1].frame->height == H && out[1].frame->format == AV_PIX_FMT_NV12, "%dx: picture format", n);
			}
			freeAll(out);
		}

		// --- fast quality: made at 720p, but the picture handed on is still full size
		printf("fast quality (720p inside)...\n");
		{
			configure(2, true);
			Collector col;
			FrameGen gen(streamInfo(), [&col](ChiakiFfmpegFrame f, int32_t l) { col.add(f, l); }, stats);
			CHECK(gen.init(model), "init");
			for (int k = 0; k < 4; k++)
				feed(gen, frameAt(k * T, k * 16), 0);
			CHECK(settle(gen), "pipeline did not settle");
			std::vector<ChiakiFfmpegFrame> out = col.take();
			CHECK(out.size() == 6, "fast: expected 6 pictures, got %zu", out.size());
			for (auto &f : out)
				CHECK(f.frame->width == W && f.frame->height == H, "fast: pictures must be full size, got %dx%d", f.frame->width, f.frame->height);
			freeAll(out);
		}

		// --- gap, recovered frame, scene cut, loss counting, reset, dropping
		printf("gap / recovered / scene cut...\n");
		{
			configure(2, false);
			Collector col;
			FrameGen gen(streamInfo(), [&col](ChiakiFfmpegFrame f, int32_t l) { col.add(f, l); }, stats);
			CHECK(gen.init(model), "init");
			for (int k = 0; k < 3; k++)
				feed(gen, frameAt(k * T, k * 16), 0);
			CHECK(settle(gen), "settle");
			CHECK(col.count() == 4, "after 3 frames: expected 4 pictures, got %zu", col.count());
			feed(gen, frameAt(2 * T + 3 * T, 40), 2); // three intervals later: frames were lost, and the source says 2
			CHECK(settle(gen), "settle");
			CHECK(col.count() == 5, "gap: the held frame goes out alone (+1), got %zu", col.count());
			feed(gen, frameAt(7 * T, 0, true), 0);   // recovered after packet loss
			CHECK(settle(gen), "settle");
			CHECK(col.count() == 7, "recovered: held + recovered pass through (+2), got %zu", col.count());
			feed(gen, frameAt(8 * T, 16), 0);
			CHECK(settle(gen), "settle");
			CHECK(col.count() == 7, "after a recovery the next frame is only held, got %zu", col.count());
			feed(gen, ChiakiFfmpegFrame{makeSolid(235), 9 * T, T, false}, 0); // ramp -> flat white: a hard cut
			CHECK(settle(gen), "settle");
			CHECK(col.count() == 8, "scene cut: the held frame goes out alone (+1), got %zu", col.count());
			feed(gen, ChiakiFfmpegFrame{makeSolid(234), 10 * T, T, false}, 0); // same scene again
			CHECK(settle(gen), "settle");
			CHECK(col.count() == 10, "same scene after a cut: normal generation (+2), got %zu", col.count());
			int32_t total_lost = 0;
			{
				std::lock_guard<std::mutex> g(col.m);
				for (int32_t l : col.lost) total_lost += l;
			}
			CHECK(total_lost == 2, "lost-frame count must arrive exactly once, got %d", total_lost);
			std::vector<ChiakiFfmpegFrame> out = col.take();
			freeAll(out);
		}

		printf("reset...\n");
		{
			configure(2, false);
			Collector col;
			FrameGen gen(streamInfo(), [&col](ChiakiFfmpegFrame f, int32_t l) { col.add(f, l); }, stats);
			CHECK(gen.init(model), "init");
			for (int k = 0; k < 3; k++)
				feed(gen, frameAt(k * T, k * 16), 0);
			CHECK(settle(gen), "settle");
			const size_t before = col.count();
			gen.reset();
			feed(gen, frameAt(100 * T, 0), 0);
			CHECK(settle(gen), "settle");
			CHECK(col.count() == before, "after a reset the first frame is only held (no output), got %zu vs %zu", col.count(), before);
			feed(gen, frameAt(101 * T, 16), 0);
			CHECK(settle(gen), "settle");
			CHECK(col.count() == before + 2, "then generation continues, got %zu", col.count());
			std::vector<ChiakiFfmpegFrame> out = col.take();
			freeAll(out);
		}

		printf("overload drops frames instead of piling up...\n");
		{
			configure(4, false);
			Collector col;
			FrameStats local_stats;
			FrameGen gen(streamInfo(), [&col](ChiakiFfmpegFrame f, int32_t l) { col.add(f, l); }, local_stats);
			CHECK(gen.init(model), "init");
			for (int k = 0; k < 40; k++) // 40 frames at once: far more than the pipeline can take
				gen.submit(frameAt(k * T, k * 4), 0);
			CHECK(settle(gen, 15000), "settle");
			int32_t total_lost = 0;
			{
				std::lock_guard<std::mutex> g(col.m);
				for (int32_t l : col.lost) total_lost += l;
			}
			CHECK(col.count() > 0, "something came out");
			CHECK(total_lost > 0, "dropped frames must be reported as lost, got %d", total_lost);
			std::vector<ChiakiFfmpegFrame> out = col.take();
			CHECK(strictlyIncreasing(out), "timestamps must increase even after drops");
			freeAll(out);
		}

		// --- the live toggle (Ctrl+G), through the FrameProcessor
		printf("live toggle...\n");
		{
			configure(2, false);
			LiveState &live = LiveState::get();
			live.setFrameGenRequested(false);
			Collector col;
			fluxa::FrameProcessor proc(streamInfo(), [&col](ChiakiFfmpegFrame f, int32_t l) { col.add(f, l); });
			ChiakiFfmpegFrame f = frameAt(0);
			AVFrame *p = f.frame;
			proc.process(f, 0);
			CHECK(col.count() == 1 && col.frames[0].frame == p, "off: the frame passes through untouched and at once");
			CHECK(live.mode() == fluxa::FrameGenMode::Off, "off: mode");
			std::vector<ChiakiFfmpegFrame> out = col.take();
			freeAll(out);

			live.setFrameGenRequested(true);
			for (int k = 1; k <= 4; k++) {
				proc.process(frameAt(k * T, k * 16), 0);
				std::this_thread::sleep_for(milliseconds(30)); // like a stream: frames do not all arrive at once
			}
			const auto deadline = steady_clock::now() + seconds(8);
			while (col.count() < 6 && steady_clock::now() < deadline)
				std::this_thread::sleep_for(milliseconds(20));
			CHECK(col.count() >= 4, "on: pictures come out through the pipeline, got %zu", col.count());
			CHECK(live.mode() == fluxa::FrameGenMode::Active, "on: mode Active");
			out = col.take();
			freeAll(out);

			live.setFrameGenRequested(false);
			ChiakiFfmpegFrame g = frameAt(50 * T);
			AVFrame *pg = g.frame;
			proc.process(g, 0);
			CHECK(col.count() == 1 && col.frames[0].frame == pg, "off again: pass-through at once");
			CHECK(live.mode() == fluxa::FrameGenMode::Off, "off again: mode");
			out = col.take();
			freeAll(out);
		}

		// --- settings and per-game profiles are saved to JSON and come back after a restart
		printf("settings storage...\n");
		{
			QStandardPaths::setTestModeEnabled(true); // a throw-away config folder: the real file is untouched
			QString file_path;
			{
				fluxa::QmlBridge first;
				file_path = first.settingsFilePath();
				QFile::remove(file_path);
			}
			{
				fluxa::QmlBridge a;
				a.setPreset("quality");
				a.setSharpening(0.4);
				a.setSceneCutThreshold(0.6);
				a.setStartWithFrameGen(true);
				a.setGpuCheckDone(true);
				a.setFrameGenMultiplier(3);
				a.setFrameGenQuality(1);
				a.setPreferredScreen("\\\\.\\DISPLAY2");
				LiveState::get().setRifeBenchmark(10.4, 5.0, 3.5);
				CHECK(!a.hasProfile("PPSA00001"), "no profile before saving");
				a.saveProfile("PPSA00001", "Test Game");
				CHECK(a.hasProfile("PPSA00001"), "profile saved");
				a.saveProfile("PPSA00001", "Test Game renamed");
				CHECK(a.profiles().size() == 1, "saving again replaces, not adds");
				a.setSharpening(0.0);
				a.setPreset("performance");
				a.setFrameGenMultiplier(0); // after saving the profile (3x, quality 1): restoring the profile must bring 3x back
				a.setFrameGenQuality(2);
				LiveState::get().setRifeBenchmark(0.0, 0.0, 0.0);
			}
			CHECK(QFile::exists(file_path), "settings file written: %s", qPrintable(file_path));
			{
				fluxa::QmlBridge b;
				CHECK(b.preset() == "performance", "preset restored, got %s", qPrintable(b.preset()));
				CHECK(std::fabs(b.sharpening() - 0.0) < 1e-9, "sharpening restored");
				CHECK(std::fabs(b.sceneCutThreshold() - 0.6) < 1e-9, "scene-cut threshold restored");
				CHECK(b.startWithFrameGen(), "start-with-frame-generation restored");
				CHECK(b.gpuCheckDone(), "gpu check flag restored");
				CHECK(b.frameGenMultiplier() == 0 && b.frameGenQuality() == 2, "multiplier (Auto) and quality restored, got %d / %d", b.frameGenMultiplier(), b.frameGenQuality());
				CHECK(b.preferredScreen() == "\\\\.\\DISPLAY2", "chosen screen restored, got %s", qPrintable(b.preferredScreen()));
				CHECK(std::fabs(LiveState::get().sceneCutThreshold() - 0.6) < 1e-3, "live scene-cut value set from the file");
				const QVariantMap profile = b.applyProfileFor("PPSA00001");
				CHECK(profile.value("name").toString() == "Test Game renamed", "profile name");
				CHECK(b.preset() == "quality" && std::fabs(b.sharpening() - 0.4) < 1e-9, "profile applied");
				CHECK(b.frameGenMultiplier() == 3 && b.frameGenQuality() == 1, "the profile brings back its multiplier and quality, got %d / %d", b.frameGenMultiplier(), b.frameGenQuality());
				CHECK(b.screens().isEmpty() && b.refreshRate() == 0, "without a GUI there are no screens (and no crash)");
				CHECK(b.applyProfileFor("NOPE").isEmpty(), "unknown game: no profile");
				b.deleteProfile("PPSA00001");
				CHECK(!b.hasProfile("PPSA00001"), "profile deleted");
			}
			QFile::remove(file_path);
			LiveState::get().setFrameGenRequested(false);
		}

		// --- network recommendation rules (pure function)
		printf("network recommendation...\n");
		{
			auto report = [](double link, bool wireless, double capacity, double loss, double jitter) {
				fluxa::NetworkReport r;
				r.ok = true; r.linkMbps = link; r.wireless = wireless;
				r.capacityKnown = capacity > 0; r.capacityMbps = capacity;
				r.lossPercent = loss; r.jitterMs = jitter; r.sent = 20; r.received = 20;
				return r;
			};
			fluxa::Recommendation a = fluxa::recommend(report(1000, false, 94, 0, 0.2));
			CHECK(a.resolution == 4 && a.fps == 60 && a.bitrateMbps >= 20 && a.bitrateMbps <= 30, "100 Mbps cable: %d/%d/%d", a.resolution, a.fps, a.bitrateMbps);
			fluxa::Recommendation b = fluxa::recommend(report(866, true, 0, 0.5, 3));
			CHECK(b.resolution == 4 && b.fps == 60 && b.bitrateMbps == 50, "good Wi-Fi: %d/%d/%d", b.resolution, b.fps, b.bitrateMbps);
			fluxa::Recommendation c = fluxa::recommend(report(1000, false, 94, 5.0, 0.2));
			CHECK(c.resolution == 3 && c.bitrateMbps < a.bitrateMbps, "lossy: %d/%d/%d", c.resolution, c.fps, c.bitrateMbps);
			fluxa::Recommendation d = fluxa::recommend(report(1000, false, 20, 0, 1));
			CHECK(d.resolution == 3 && d.fps == 60 && d.bitrateMbps >= 6 && d.bitrateMbps <= 12, "slow: %d/%d/%d", d.resolution, d.fps, d.bitrateMbps);
			fluxa::Recommendation e = fluxa::recommend(report(1000, false, 4, 0, 1));
			CHECK(e.resolution == 1 && e.fps == 30 && e.bitrateMbps == 2, "very slow: %d/%d/%d", e.resolution, e.fps, e.bitrateMbps);
			fluxa::NetworkReport rest = report(1000, false, 0, 0, 6.9);
			rest.reliable = false;
			fluxa::Recommendation f = fluxa::recommend(rest);
			CHECK(f.bitrateMbps <= 30 && f.reason.contains("Cautious"), "rest mode: %d Mbps, %s", f.bitrateMbps, qPrintable(f.reason));
			CHECK(fluxa::recommend(report(1000, false, 0, 0, 0.2)).bitrateMbps == 50, "a reliable fast line may use up to 50 Mbps");
			fluxa::NetworkReport failed; failed.ok = false; failed.error = "no answer";
			CHECK(fluxa::recommend(failed).reason == "no answer", "failure reason passed through");
			for (double speed : {1.0, 3.0, 6.0, 12.0, 25.0, 60.0, 200.0, 5000.0}) {
				fluxa::Recommendation r = fluxa::recommend(report(speed, false, 0, 0, 0));
				CHECK(r.bitrateMbps >= 2 && r.bitrateMbps <= 100 && r.resolution >= 1 && r.resolution <= 4 && (r.fps == 30 || r.fps == 60), "range at %.0f Mbps", speed);
			}
		}

		printf("generation advice...\n");
		{
			// the numbers measured on the RTX 5080: 10.4 ms native, 5.0 ms at 720p, 3.5 ms at 540p
			fluxa::GenerationAdvice a = fluxa::adviseGeneration(10.4, 5.0, 3.5, 60, 165);
			CHECK(a.possible && a.multiplier == 3 && a.quality == 1 && std::fabs(a.outFps - 180) < 1e-6, "165 Hz: %dx quality %d -> %.0f fps", a.multiplier, a.quality, a.outFps);
			fluxa::GenerationAdvice b = fluxa::adviseGeneration(10.4, 5.0, 3.5, 60, 120);
			CHECK(b.possible && b.multiplier == 2 && b.quality == 0, "120 Hz: %dx quality %d", b.multiplier, b.quality);
			fluxa::GenerationAdvice c = fluxa::adviseGeneration(10.4, 5.0, 3.5, 60, 240);
			CHECK(c.possible && c.multiplier == 4 && c.quality == 2, "240 Hz: %dx quality %d", c.multiplier, c.quality);
			fluxa::GenerationAdvice d = fluxa::adviseGeneration(40.0, 20.0, 14.0, 60, 120);
			CHECK(!d.possible && !d.text.isEmpty(), "a slow card is told frame generation is not worth it");
			fluxa::GenerationAdvice e = fluxa::adviseGeneration(10.4, 5.0, 3.5, 60, 0);
			CHECK(e.possible && e.multiplier == 2, "unknown screen: 2x, got %dx", e.multiplier);
			fluxa::GenerationAdvice f = fluxa::adviseGeneration(10.4, 5.0, 3.5, 30, 165);
			CHECK(f.possible && f.multiplier == 4 && std::fabs(f.outFps - 120) < 1e-6, "30 fps stream on 165 Hz: %dx -> %.0f fps", f.multiplier, f.outFps);
			CHECK(!fluxa::adviseGeneration(0, 0, 0, 60, 120).possible, "no measurement: no advice");
		}

		printf("network measurement (127.0.0.1)...\n");
		{
			int last_done = 0;
			const fluxa::NetworkReport r = fluxa::measureNetwork("127.0.0.1", [&](int done, int total) { last_done = done; (void)total; });
			CHECK(r.ok, "loopback test failed: %s", qPrintable(r.error));
			CHECK(r.sent == 20 && r.received == 20 && r.lossPercent == 0.0, "loopback loss: %d of %d answered", r.received, r.sent);
			CHECK(r.avgMs >= 0.0 && r.avgMs < 5.0, "loopback latency %.2f ms", r.avgMs);
			CHECK(last_done == 36, "progress reached %d of 36", last_done);
			const fluxa::NetworkReport bad = fluxa::measureNetwork("not a host name.invalid");
			CHECK(!bad.ok && !bad.error.isEmpty(), "an unknown host gives an error message");
		}
	}

	// --- the speed check: a real-time 60 fps stream through the real pipeline, per setting
	printf("simulated 60 fps stream (8 s each; the output rate is measured over the last 4 s)...\n");
	struct Case { const char *name; int request; bool fast; int refresh; double min_fps; };
	const Case cases[] = {
		{"2x best",                            2, false, 0,   108.0},
		{"2x fast",                            2, true,  0,   108.0},
		{"3x (starts at what fits)",           3, false, 0,   150.0},
		{"4x (starts at what fits)",           4, false, 0,   0.0},   // reported; depends on how fast the GPU is
		{"Auto at 165 Hz",                     0, false, 165, 150.0},
		{"4x, fast only",                      4, true,  0,   0.0},
	};
	for (const Case &c : cases) {
		const SimResult r = simulate(model, c.request, c.fast, 8.0, c.refresh);
		printf("   %-36s in %5.1f fps -> out %6.1f fps | settled at %dx %s, load %d%%%s | timestamps %s\n",
			c.name, r.in_fps, r.out_fps, r.multiplier, r.scale == 0 ? "best" : (r.scale >= 720 ? "fast" : "turbo"), r.load, r.bypass ? ", BYPASS" : "", r.increasing ? "increase" : "NOT INCREASING");
		CHECK(r.increasing, "%s: timestamps must increase", c.name);
		if (c.min_fps > 0.0)
			CHECK(r.out_fps >= c.min_fps, "%s: expected at least %.0f fps out, got %.1f", c.name, c.min_fps, r.out_fps);
	}

	printf(failures ? "\n%d CHECK(S) FAILED\n" : "\nALL CHECKS PASSED\n", failures);
	return failures ? 1 : 0;
}
