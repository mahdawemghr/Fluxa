// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL
//
// Offline test for FrameGen2x (no PS5 needed). Feeds fake 1080p NV12 frames and checks the
// output order, timestamps, gap/recovery handling and ownership, then measures what the CPU
// path costs per frame.
//
// Build:  cmake --build build --target fluxa-framegen-test
// Run:    <folder with the app's DLLs>\fluxa-framegen-test.exe <path to models\rife-v4.6>

#include <fluxa/frame_gen_2x.h>
#include <fluxa/frame_processor.h>
#include <fluxa/live_state.h>
#include <fluxa/qml_bridge.h>
#include <fluxa/network_test.h>

#include <QCoreApplication>
#include <QFile>
#include <QStandardPaths>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

extern "C" {
#include <libavutil/frame.h>
}

using fluxa::FrameGen2x;
using fluxa::FrameStats;

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; printf("FAIL line %d: %s  ", __LINE__, #cond); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const int W = 1920, H = 1080;

// Fake NV12 picture: a horizontal brightness ramp that is shifted sideways by `shift` pixels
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

// Fake NV12 picture of one flat brightness (for a hard scene change against the ramp)
static AVFrame *makeSolid(uint8_t luma)
{
	AVFrame *f = makeFrame(0);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++)
			f->data[0][y * f->linesize[0] + x] = luma;
	return f;
}

static double meanLuma(const AVFrame *f)
{
	double sum = 0;
	for (int y = 0; y < H; y += 4)
		for (int x = 0; x < W; x += 4)
			sum += f->data[0][y * f->linesize[0] + x];
	return sum / ((H / 4) * (W / 4));
}

static ChiakiFfmpegFrame frameAt(int shift, double pts, double duration, bool recovered = false)
{
	return ChiakiFfmpegFrame{makeFrame(shift), pts, duration, recovered};
}

static void freeAll(std::vector<ChiakiFfmpegFrame> &v)
{
	for (auto &f : v)
		av_frame_free(&f.frame);
	v.clear();
}

int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	if (argc < 2) {
		printf("usage: fluxa-framegen-test <model dir, e.g. ...\\models\\rife-v4.6>\n");
		return 2;
	}
	const QString model = QString::fromLocal8Bit(argv[1]);

	// Optional: FLUXA_NET_TEST_ADDRESS=<ip> measures that address (for example the console) and exits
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

	fluxa::StreamInfo info;
	info.source_name = "test";
	info.width = W;
	info.height = H;
	info.fps = 60;
	FrameGen2x gen(info);
	if (!gen.init(model.toStdWString())) {
		printf("FAIL: could not start RIFE (model dir or GPU)\n");
		return 2;
	}

	FrameStats stats;
	std::vector<ChiakiFfmpegFrame> out;
	const double T = 1.0 / 60.0;
	std::vector<double> lumaA, lumaB;

	// --- normal sequence: 5 real frames -> first is held, each next one releases 2 frames
	printf("normal sequence...\n");
	std::vector<ChiakiFfmpegFrame> all; // everything released, kept to check order
	for (int k = 0; k < 5; k++) {
		out.clear();
		gen.process(frameAt(k * 16, k * T, T), out, stats);
		if (k == 0) {
			CHECK(out.empty(), "first frame must be held, got %zu outputs", out.size());
		} else {
			CHECK(out.size() == 2, "frame %d: expected 2 outputs, got %zu", k, out.size());
			if (out.size() == 2) {
				const double a_pts = (k - 1) * T;
				CHECK(std::fabs(out[0].pts - (a_pts + T)) < 1e-9, "held frame pts %.6f != %.6f", out[0].pts, a_pts + T);
				CHECK(std::fabs(out[1].pts - (a_pts + 1.5 * T)) < 1e-9, "generated frame pts %.6f != %.6f", out[1].pts, a_pts + 1.5 * T);
				CHECK(std::fabs(out[0].duration - T / 2) < 1e-9 && std::fabs(out[1].duration - T / 2) < 1e-9, "durations");
				// the generated picture should look like it lies between A and B (brightness ramp moved 8 px)
				const AVFrame *src_a = out[0].frame;
				const double la = meanLuma(src_a), lm = meanLuma(out[1].frame);
				CHECK(std::fabs(lm - la) < 8.0, "generated frame luma %.2f is far from source %.2f", lm, la);
				CHECK(out[1].frame->width == W && out[1].frame->height == H && out[1].frame->format == AV_PIX_FMT_NV12, "generated frame format");
			}
		}
		for (auto &f : out) all.push_back(f);
		out.clear();
	}
	CHECK(all.size() == 8, "total outputs %zu != 8", all.size());
	for (size_t i = 1; i < all.size(); i++)
		CHECK(all[i].pts > all[i - 1].pts, "pts not increasing at %zu", i);
	freeAll(all);

	// --- gap (a lost frame): the held frame is released alone, no generated frame across the gap
	printf("gap...\n");
	gen.process(frameAt(80, 4 * T + 3 * T, T), out, stats); // 3 intervals after the last one
	CHECK(out.size() == 1, "gap: expected the held frame only, got %zu", out.size());
	freeAll(out);

	// --- recovered frame (after packet loss): held frame released, recovered frame passes straight on
	printf("recovered...\n");
	gen.process(frameAt(0, 8 * T, T, true), out, stats);
	CHECK(out.size() == 2, "recovered: expected held + recovered, got %zu", out.size());
	freeAll(out);

	// --- next normal frame after a recovery is simply held again
	gen.process(frameAt(16, 9 * T, T), out, stats);
	CHECK(out.empty(), "frame after recovery must be held, got %zu", out.size());

	// --- scene cut: a ramp picture followed by a flat white one. The held (ramp) frame goes out alone.
	printf("scene cut...\n");
	gen.process(ChiakiFfmpegFrame{makeSolid(235), 10 * T, T, false}, out, stats);
	CHECK(out.size() == 1, "scene cut: expected the held frame only, got %zu", out.size());
	freeAll(out);
	// the next flat frame is the same scene as the one before: normal generation again
	gen.process(ChiakiFfmpegFrame{makeSolid(234), 11 * T, T, false}, out, stats);
	CHECK(out.size() == 2, "after a cut, same scene: expected 2 outputs, got %zu", out.size());
	freeAll(out);

	// --- timing: what the CPU path costs per real frame at 1080p
	printf("timing 120 frames (1080p)...\n");
	const int N = 120;
	std::vector<double> ms;
	for (int k = 0; k < N; k++) {
		ChiakiFfmpegFrame f = frameAt(k * 8, (10 + k) * T, T);
		const auto t0 = std::chrono::steady_clock::now();
		gen.process(f, out, stats);
		const auto t1 = std::chrono::steady_clock::now();
		if (k >= 5) // skip warm-up
			ms.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
		freeAll(out);
		stats.reportIfDue(static_cast<int64_t>(std::chrono::duration_cast<std::chrono::microseconds>(t1.time_since_epoch()).count()));
	}
	double sum = 0, mx = 0;
	for (double v : ms) { sum += v; if (v > mx) mx = v; }
	printf("process() per real frame (without GPU download, test frames are already in memory): avg %.2f ms, max %.2f ms  (budget at 60 fps: 16.7 ms)\n", sum / ms.size(), mx);

	// --- load governor: frames spaced 1/240 s apart (4.2 ms) cannot be generated in time (about 16 ms
	// each), so after ~75 frames generation must switch itself off and pass frames through untouched.
	printf("load governor...\n");
	{
		FrameGen2x slow_gen(info);
		FrameStats slow_stats;
		slow_gen.init(model.toStdWString());
		const double fast = 1.0 / 240.0;
		std::vector<ChiakiFfmpegFrame> slow_out;
		for (int k = 0; k < 100; k++) {
			slow_gen.process(frameAt(k, k * fast, fast), slow_out, slow_stats);
			freeAll(slow_out);
		}
		ChiakiFfmpegFrame probe = frameAt(0, 100 * fast, fast);
		AVFrame *probe_ptr = probe.frame;
		slow_gen.process(probe, slow_out, slow_stats);
		CHECK(slow_out.size() == 1 && slow_out[0].frame == probe_ptr, "governor: expected the frame passed through untouched (got %zu outputs)", slow_out.size());
		if (slow_out.size() == 1)
			CHECK(std::fabs(slow_out[0].pts - 100 * fast) < 1e-9, "governor: passed-through frame must keep its own timestamp");
		freeAll(slow_out);
	}

	// --- FrameProcessor with the live on/off switch (Ctrl+G in the app). Needs the model next to this exe
	// at fluxa/models/rife-v4.6, like in the deployed app.
	printf("live toggle...\n");
	{
		fluxa::LiveState &live = fluxa::LiveState::get();
		live.setFrameGenRequested(false);
		fluxa::FrameProcessor proc(info);
		auto feed = [&](double pts, bool *same_pointer = nullptr) {
			ChiakiFfmpegFrame f = frameAt(static_cast<int>(pts / T), pts, T);
			AVFrame *p = f.frame;
			std::vector<ChiakiFfmpegFrame> r = proc.process(f); // copy: the returned list is reused by the next call
			if (same_pointer)
				*same_pointer = r.size() == 1 && r[0].frame == p;
			const size_t n = r.size();
			freeAll(r);
			return n;
		};
		bool same = false;
		CHECK(feed(0 * T, &same) == 1 && same, "off: frame must pass through untouched");
		CHECK(live.mode() == fluxa::FrameGenMode::Off, "off: mode should be Off");

		live.setFrameGenRequested(true);
		CHECK(feed(1 * T) == 0, "on: first frame is held");
		CHECK(feed(2 * T) == 2, "on: second frame releases held + generated");
		CHECK(live.mode() == fluxa::FrameGenMode::Active, "on: mode should be Active");

		live.setFrameGenRequested(false);
		CHECK(feed(3 * T, &same) == 1 && same, "off again: frame passes through untouched");
		CHECK(live.mode() == fluxa::FrameGenMode::Off, "off again: mode should be Off");

		live.setFrameGenRequested(true);
		CHECK(feed(4 * T) == 0, "on again: first frame is held (model already loaded)");
		CHECK(feed(5 * T) == 2, "on again: next frame releases 2");
		live.setFrameGenRequested(false);
	}

	// --- settings and per-game profiles are saved to JSON and come back after a restart.
	// Qt test mode points the config folder at a throw-away place, so the real settings file is untouched.
	printf("settings storage...\n");
	{
		QStandardPaths::setTestModeEnabled(true);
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
			CHECK(!a.hasProfile("PPSA00001"), "no profile before saving");
			a.saveProfile("PPSA00001", "Test Game");
			CHECK(a.hasProfile("PPSA00001"), "profile saved");
			CHECK(a.profiles().size() == 1, "one profile");
			a.saveProfile("PPSA00001", "Test Game renamed");
			CHECK(a.profiles().size() == 1, "saving again replaces, not adds");
			a.setSharpening(0.0);
			a.setPreset("performance");
		} // destroying the bridge writes pending changes
		CHECK(QFile::exists(file_path), "settings file written: %s", qPrintable(file_path));
		{
			fluxa::QmlBridge b; // a new start: everything must be read back
			CHECK(b.preset() == "performance", "preset restored, got %s", qPrintable(b.preset()));
			CHECK(std::fabs(b.sharpening() - 0.0) < 1e-9, "sharpening restored");
			CHECK(std::fabs(b.sceneCutThreshold() - 0.6) < 1e-9, "scene-cut threshold restored");
			CHECK(b.startWithFrameGen(), "start-with-frame-generation restored");
			CHECK(b.gpuCheckDone(), "gpu check flag restored");
			CHECK(std::fabs(fluxa::LiveState::get().sceneCutThreshold() - 0.6) < 1e-3, "live scene-cut value set from the file");
			CHECK(b.profiles().size() == 1, "profile restored");
			// applying the saved profile brings back the values it was saved with (quality, sharpening 0.4)
			const QVariantMap profile = b.applyProfileFor("PPSA00001");
			CHECK(profile.value("name").toString() == "Test Game renamed", "profile name");
			CHECK(b.preset() == "quality" && std::fabs(b.sharpening() - 0.4) < 1e-9, "profile applied: preset=%s sharpening=%.2f", qPrintable(b.preset()), b.sharpening());
			CHECK(std::fabs(fluxa::LiveState::get().sharpening() - 0.4) < 1e-3, "live sharpening follows the profile");
			CHECK(b.applyProfileFor("NOPE").isEmpty(), "unknown game: no profile");
			b.deleteProfile("PPSA00001");
			CHECK(!b.hasProfile("PPSA00001"), "profile deleted");
		}
		QFile::remove(file_path);
		fluxa::LiveState::get().setFrameGenRequested(false);
	}

	// --- network recommendation rules (pure function, no network needed)
	printf("network recommendation...\n");
	{
		auto report = [](double link, bool wireless, double capacity, double loss, double jitter) {
			fluxa::NetworkReport r;
			r.ok = true; r.linkMbps = link; r.wireless = wireless;
			r.capacityKnown = capacity > 0; r.capacityMbps = capacity;
			r.lossPercent = loss; r.jitterMs = jitter; r.sent = 20; r.received = 20;
			return r;
		};
		// this setup: a PC on a 1 Gbps cable, the PS5 on a 100 Mbps cable (path measured at about 94 Mbps)
		fluxa::Recommendation a = fluxa::recommend(report(1000, false, 94, 0, 0.2));
		CHECK(a.resolution == 4 && a.fps == 60 && a.bitrateMbps >= 20 && a.bitrateMbps <= 30, "100 Mbps cable: %d/%d/%d Mbps", a.resolution, a.fps, a.bitrateMbps);
		// good Wi-Fi: capped at the highest bitrate Chiaki-ng should ask for
		fluxa::Recommendation b = fluxa::recommend(report(866, true, 0, 0.5, 3));
		CHECK(b.resolution == 4 && b.fps == 60 && b.bitrateMbps == 50, "good Wi-Fi: %d/%d/%d", b.resolution, b.fps, b.bitrateMbps);
		// lossy: one resolution step and 30% less bitrate than the same line without loss
		fluxa::Recommendation c = fluxa::recommend(report(1000, false, 94, 5.0, 0.2));
		CHECK(c.resolution == 3 && c.bitrateMbps < a.bitrateMbps, "lossy: %d/%d/%d", c.resolution, c.fps, c.bitrateMbps);
		// slow: 20 Mbps path -> 720p
		fluxa::Recommendation d = fluxa::recommend(report(1000, false, 20, 0, 1));
		CHECK(d.resolution == 3 && d.fps == 60 && d.bitrateMbps >= 6 && d.bitrateMbps <= 12, "slow: %d/%d/%d", d.resolution, d.fps, d.bitrateMbps);
		// very slow
		fluxa::Recommendation e = fluxa::recommend(report(1000, false, 4, 0, 1));
		CHECK(e.resolution == 1 && e.fps == 30 && e.bitrateMbps == 2, "very slow: %d/%d/%d", e.resolution, e.fps, e.bitrateMbps);
		// a console in rest mode (slow, uneven answers): a cautious guess, never the 50 Mbps a fast line would get
		fluxa::NetworkReport rest = report(1000, false, 0, 0, 6.9);
		rest.reliable = false;
		fluxa::Recommendation f = fluxa::recommend(rest);
		CHECK(f.bitrateMbps <= 30 && f.reason.contains("Cautious"), "rest mode: %d Mbps, %s", f.bitrateMbps, qPrintable(f.reason));
		CHECK(fluxa::recommend(report(1000, false, 0, 0, 0.2)).bitrateMbps == 50, "a reliable fast line may use up to 50 Mbps");
		// a failed test says why instead of recommending numbers
		fluxa::NetworkReport failed; failed.ok = false; failed.error = "no answer";
		CHECK(fluxa::recommend(failed).reason == "no answer", "failure reason passed through");
		// values always inside what the Chiaki-ng sliders accept
		for (double speed : {1.0, 3.0, 6.0, 12.0, 25.0, 60.0, 200.0, 5000.0}) {
			fluxa::Recommendation r = fluxa::recommend(report(speed, false, 0, 0, 0));
			CHECK(r.bitrateMbps >= 2 && r.bitrateMbps <= 100 && r.resolution >= 1 && r.resolution <= 4 && (r.fps == 30 || r.fps == 60), "range at %.0f Mbps", speed);
		}
	}

	// --- the real measurement, against this PC itself (needs no console): all probes must come back
	printf("network measurement (127.0.0.1)...\n");
	{
		int last_done = 0;
		const fluxa::NetworkReport r = fluxa::measureNetwork("127.0.0.1", [&](int done, int total) { last_done = done; (void)total; });
		CHECK(r.ok, "loopback test failed: %s", qPrintable(r.error));
		CHECK(r.sent == 20 && r.received == 20 && r.lossPercent == 0.0, "loopback loss: %d of %d answered", r.received, r.sent);
		CHECK(r.avgMs >= 0.0 && r.avgMs < 5.0, "loopback latency %.2f ms", r.avgMs);
		CHECK(last_done == 36, "progress reached %d of 36", last_done);
		printf("   loopback: avg %.3f ms, jitter %.3f ms, link %.0f Mbps (%s), path speed %s\n", r.avgMs, r.jitterMs, r.linkMbps, qPrintable(r.adapterName), r.capacityKnown ? "measured" : "too fast to measure");
		const fluxa::NetworkReport bad = fluxa::measureNetwork("not a host name.invalid");
		CHECK(!bad.ok && !bad.error.isEmpty(), "an unknown host gives an error message");
	}

	printf(failures ? "\n%d CHECK(S) FAILED\n" : "\nALL CHECKS PASSED\n", failures);
	return failures ? 1 : 0;
}
