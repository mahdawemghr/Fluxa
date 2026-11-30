// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: the frame-processing stage. It sits between video decoding and display:
//
//   input source -> decode -> FrameProcessor -> sink (display, libplacebo)
//
// Default: pass-through. Every frame goes in and the same frame comes out, unchanged and at once.
// Frame generation (frame_gen.h) is switched on and off live through LiveState (hotkey Ctrl+G, the
// stream menu, the settings page, or FLUXA_FRAMEGEN at startup). The AI model is loaded the first time
// it is turned on, so nothing is paid if it is never used. Needs a build that includes RIFE.
//
// Frames reach the sink through a callback, because the generator delivers from its own threads, a
// little later than they went in, and sometimes several for one.

#pragma once

#include <fluxa/frame_stats.h>
#include <fluxa/input_source.h>

#include <cstdint>
#include <functional>
#include <memory>

namespace fluxa {

class FrameGen;

class FrameProcessor
{
public:
	// Called for every picture to display, in display order, possibly from another thread. Takes
	// ownership of frame.frame. `frames_lost` is how many source frames were lost before it.
	using Sink = std::function<void(ChiakiFfmpegFrame frame, int32_t frames_lost)>;

	FrameProcessor(const StreamInfo &info, Sink sink);
	~FrameProcessor();

	// Takes ownership of `frame` (its AVFrame). Call from one thread only (the GUI frame thread does).
	void process(ChiakiFfmpegFrame frame, int32_t frames_lost);

private:
	void startFrameGen(); // loads the model; sets framegen_failed if that is impossible

	StreamInfo info;
	Sink sink;
	FrameStats stats;
	std::unique_ptr<FrameGen> framegen; // null until first turned on (or if it could not start)
	bool framegen_failed = false;
	bool gen_active = false; // what we are currently doing (follows LiveState)
};

} // namespace fluxa
