// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: the frame-processing stage. It sits between video decoding and display:
//
//   input source -> decode -> FrameProcessor -> display (libplacebo)
//
// Default: pass-through. Every frame goes in and the same frame comes out, unchanged.
// Frame generation (2x, see frame_gen_2x.h) is switched on and off live through LiveState
// (hotkey Ctrl+G, or FLUXA_FRAMEGEN=2x at startup). The AI model is loaded the first time it is
// turned on, so nothing is paid if it is never used. Needs a build that includes RIFE.
//
// Later milestones fill it in without changing how it is called.
//
// Not thread-safe: call it from one thread only (the GUI frame thread does).

#pragma once

#include <fluxa/frame_stats.h>
#include <fluxa/input_source.h>

#include <memory>
#include <vector>

namespace fluxa {

class FrameGen2x;

class FrameProcessor
{
public:
	explicit FrameProcessor(const StreamInfo &info);
	~FrameProcessor();

	// Takes ownership of `frame` (its AVFrame). Returns the frames to display, in display order.
	// The caller takes ownership of every returned AVFrame. The returned list stays valid until
	// the next call to process(). It can be empty (a frame held back for one interval) or hold
	// more than one frame (frame generation).
	const std::vector<ChiakiFfmpegFrame> &process(ChiakiFfmpegFrame frame);

private:
	void startFrameGen(); // loads the model; sets framegen_failed if that is impossible

	StreamInfo info;
	FrameStats stats;
	std::vector<ChiakiFfmpegFrame> output;
	std::unique_ptr<FrameGen2x> framegen; // null until first turned on (or if it could not start)
	bool framegen_failed = false;
	bool gen_active = false; // what we are currently doing (follows LiveState)
};

} // namespace fluxa
