// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: live state shared between threads.
//
//   hotkey / settings screen  --requests-->  LiveState  <--publishes--  frame generator
//                                               |
//                                               +--read by-->  stats overlay, renderer
//
// Everything is atomic, so any thread can read or write without locks.

#pragma once

#include <atomic>

namespace fluxa {

enum class FrameGenMode : int
{
	Off = 0,         // not requested: frames pass through
	Active = 1,      // generating frames
	Paused = 2,      // requested, but switched off for a while because it could not keep up
	Unavailable = 3  // requested, but not possible (not built in, model missing, no GPU)
};

class LiveState
{
public:
	static LiveState &get();

	// ---- requests: what the user asked for ----

	// Frame generation on or off. At startup: on if the environment variable FLUXA_FRAMEGEN is "2x" (or 3x, 4x, auto).
	bool frameGenRequested() const { return requested.load(std::memory_order_relaxed); }
	void setFrameGenRequested(bool on);
	bool toggleFrameGen(); // returns the new value

	// How many pictures per real frame: 0 = Auto (fills the screen's refresh rate), or 2, 3, 4
	int multiplierRequest() const { return multiplier_request.load(std::memory_order_relaxed); }
	void setMultiplierRequest(int multiplier);

	// Where the in-between pictures are made: 0 = Best (the stream's full size), 1 = Fast (720p, scaled up,
	// about twice as quick), 2 = Turbo (540p, about three times as quick). It is the best the generator may
	// start with: it can still step down to a lower one when the PC cannot keep up.
	int qualityRequest() const { return quality_request.load(std::memory_order_relaxed); }
	void setQualityRequest(int quality) { quality_request.store(quality < 0 ? 0 : (quality > 2 ? 2 : quality), std::memory_order_relaxed); }

	// Refresh rate of the screen the picture is shown on (Hz); 0 = unknown. Used by Auto.
	int targetRefreshHz() const { return target_refresh_hz.load(std::memory_order_relaxed); }
	void setTargetRefreshHz(int hz) { target_refresh_hz.store(hz, std::memory_order_relaxed); }

	// ---- published by the frame generator, read by the overlay ----

	void publishMode(FrameGenMode mode) { mode_.store(static_cast<int>(mode), std::memory_order_relaxed); }
	FrameGenMode mode() const { return static_cast<FrameGenMode>(mode_.load(std::memory_order_relaxed)); }
	void publishFps(double in, double out);
	double fpsIn() const { return fps_in_x10.load(std::memory_order_relaxed) / 10.0; }
	double fpsOut() const { return fps_out_x10.load(std::memory_order_relaxed) / 10.0; }
	// What is actually used right now (the governor may have stepped down from the request).
	// `scale_height` is the height the in-between pictures are made at: 0 = the stream's own size.
	void publishGeneration(int multiplier, int scale_height, int load_percent);
	int effectiveMultiplier() const { return effective_multiplier.load(std::memory_order_relaxed); }
	int effectiveScale() const { return effective_scale.load(std::memory_order_relaxed); }
	int loadPercent() const { return load_percent.load(std::memory_order_relaxed); } // share of the frame time the generator uses

	// ---- measured speed of this PC's graphics card (0 = not measured) ----
	// milliseconds for one generated picture at the stream's own size ("native", usually 1080p), at 720p
	// and at 540p
	double rifeMsNative() const { return rife_native_x100.load(std::memory_order_relaxed) / 100.0; }
	double rifeMs720() const { return rife_720_x100.load(std::memory_order_relaxed) / 100.0; }
	double rifeMs540() const { return rife_540_x100.load(std::memory_order_relaxed) / 100.0; }
	void setRifeBenchmark(double ms_native, double ms720, double ms540);

	// ---- picture and generation tuning ----
	// Sharpening strength 0..1 (0 = off). Read by the renderer for every frame.
	double sharpening() const { return sharpening_x1000.load(std::memory_order_relaxed) / 1000.0; }
	void setSharpening(double value);
	// Scene-cut sensitivity: histogram distance above this counts as a cut (0.1..0.9, default 0.45)
	double sceneCutThreshold() const { return scene_cut_x1000.load(std::memory_order_relaxed) / 1000.0; }
	void setSceneCutThreshold(double value);

private:
	LiveState();

	std::atomic<bool> requested{false};
	std::atomic<int> multiplier_request{2};
	std::atomic<int> quality_request{0};
	std::atomic<int> target_refresh_hz{0};
	std::atomic<int> mode_{static_cast<int>(FrameGenMode::Off)};
	std::atomic<int> fps_in_x10{0};
	std::atomic<int> fps_out_x10{0};
	std::atomic<int> effective_multiplier{1};
	std::atomic<int> effective_scale{0};
	std::atomic<int> load_percent{0};
	std::atomic<int> rife_native_x100{0};
	std::atomic<int> rife_720_x100{0};
	std::atomic<int> rife_540_x100{0};
	std::atomic<int> sharpening_x1000{0};
	std::atomic<int> scene_cut_x1000{450};
};

} // namespace fluxa
