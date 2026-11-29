// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: live state shared between threads.
//
//   hotkey / later the settings screen  --requests-->  LiveState  <--publishes--  FrameProcessor
//                                                        |
//                                                        +--read by-->  stats overlay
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

	// What the user asked for. At startup: on if the environment variable FLUXA_FRAMEGEN is "2x".
	bool frameGenRequested() const { return requested.load(std::memory_order_relaxed); }
	void setFrameGenRequested(bool on);
	bool toggleFrameGen(); // returns the new value

	// Published by the frame processor once per frame / second, read by the overlay
	void publishMode(FrameGenMode mode) { mode_.store(static_cast<int>(mode), std::memory_order_relaxed); }
	FrameGenMode mode() const { return static_cast<FrameGenMode>(mode_.load(std::memory_order_relaxed)); }
	void publishFps(double in, double out);

	// Picture and generation tuning, written by the settings page, read by the renderer / generator
	// Sharpening strength 0..1 (0 = off). Read by the renderer for every frame.
	double sharpening() const { return sharpening_x1000.load(std::memory_order_relaxed) / 1000.0; }
	void setSharpening(double value);
	// Scene-cut sensitivity: histogram distance above this counts as a cut (0.1..0.9, default 0.45)
	double sceneCutThreshold() const { return scene_cut_x1000.load(std::memory_order_relaxed) / 1000.0; }
	void setSceneCutThreshold(double value);
	double fpsIn() const { return fps_in_x10.load(std::memory_order_relaxed) / 10.0; }
	double fpsOut() const { return fps_out_x10.load(std::memory_order_relaxed) / 10.0; }

private:
	LiveState();

	std::atomic<bool> requested{false};
	std::atomic<int> mode_{static_cast<int>(FrameGenMode::Off)};
	std::atomic<int> fps_in_x10{0};
	std::atomic<int> fps_out_x10{0};
	std::atomic<int> sharpening_x1000{0};
	std::atomic<int> scene_cut_x1000{450};
};

} // namespace fluxa

