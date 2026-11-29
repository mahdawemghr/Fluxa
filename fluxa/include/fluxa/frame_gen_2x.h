// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa M2b: 2x frame generation, CPU-copy proof of concept.
//
// How it works: every real frame is held back for exactly one frame. When the next real frame B
// arrives, the held frame A and the generated in-between picture are released together:
//
//   arrival:   A ........ B ........ C
//   shown:     (hold A)  A, mid(A,B), then B is held until C arrives ...
//
// All timestamps move later by one frame interval (T), so the generated frame is never "late".
// This costs about one source frame (16.7 ms at 60 fps) of extra latency, plus the AI time.
//
// Proof-of-concept path: GPU video frame -> CPU -> RGB -> RIFE -> RGB -> YUV -> display.
// The timing of each step is logged so we can see where the time goes (see FrameStats).
//
// Smart parts (M3):
//   - Scene cuts: if the picture changes completely between two frames, no generated frame is
//     made for that pair (blending across a hard cut would show a ghost image).
//   - Load governor: if generation cannot keep up with the stream for a while, it switches itself
//     off (frames pass through, no stutter) and tries again later, waiting longer each time.
//
// Only 8-bit 4:2:0 video (NV12 / YUV420P) is handled. Anything else passes through unchanged.
// Not thread-safe; used from the single GUI frame thread.

#pragma once

#include <fluxa/frame_stats.h>
#include <fluxa/input_source.h>
#include <fluxa/rife_interpolator.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct AVFrame;
struct SwsContext;

namespace fluxa {

class FrameGen2x
{
public:
	explicit FrameGen2x(const StreamInfo &info);
	~FrameGen2x();
	FrameGen2x(const FrameGen2x &) = delete;
	FrameGen2x &operator=(const FrameGen2x &) = delete;

	// Loads the AI model. False if the GPU or the model could not be set up; then the caller
	// should not use this object and pass frames through instead.
	bool init(const std::wstring &model_dir) { return rife.init(model_dir); }

	// Drops the held frame and forgets the governor's history. Call when generation is switched
	// off or on by the user, so a later start is clean.
	void reset();

	// True while the load governor has generation switched off.
	bool inBypass() const { return bypass_until_us != 0; }

	// Takes ownership of `frame`. Appends the frames to display (in order) to `out`; the caller
	// takes ownership of every AVFrame appended. May append nothing (frame is held for one frame).
	void process(ChiakiFfmpegFrame frame, std::vector<ChiakiFfmpegFrame> &out, FrameStats &stats);

private:
	using Histogram = std::array<uint32_t, 64>; // brightness histogram of a frame, for scene-cut detection

	struct Held
	{
		ChiakiFfmpegFrame frame{nullptr, 0.0, 0.0, false};
		std::vector<uint8_t> bgr; // the frame as BGR24, for the AI model
		Histogram hist{};
		bool valid() const { return frame.frame != nullptr; }
	};

	bool toSoftware(ChiakiFfmpegFrame &frame);
	bool supported(const AVFrame *frame) const;
	bool toBgr(const AVFrame *frame, std::vector<uint8_t> &bgr);
	AVFrame *fromBgr(const std::vector<uint8_t> &bgr, const AVFrame *like);
	void emitHeld(std::vector<ChiakiFfmpegFrame> &out);
	static void lumaHistogram(const AVFrame *frame, Histogram &hist);
	static double histogramDistance(const Histogram &a, const Histogram &b); // 0 = identical, 1 = nothing in common
	// Returns true if the governor just switched generation off.
	bool noteProcessingTime(int64_t us, double interval_seconds, int64_t now_us);

	StreamInfo info;
	RifeInterpolator rife;
	Held held;
	std::vector<uint8_t> current_bgr;
	std::vector<uint8_t> mid_bgr;
	double last_interval = 0.0; // seconds between the last two real frames
	SwsContext *sws_in = nullptr;
	SwsContext *sws_out = nullptr;
	bool logged_unsupported = false;

	// Load governor
	int governor_warmup = 15;          // first frames are slow (GPU pipelines are created), ignore them
	int governor_window = 0;           // frames counted in the current window
	int governor_slow = 0;             // of those, how many took longer than the frame interval
	int bypass_level = 0;              // 0 = never switched off; each switch-off waits longer
	int64_t bypass_until_us = 0;       // while now < this, frames pass through untouched (0 = active)
};

} // namespace fluxa



