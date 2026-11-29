// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: the "input source" interface.
//
// An input source is anything that produces decoded video frames for Fluxa:
//   - RemotePlaySource (M1): frames from a PS5 over Remote Play, via Chiaki-ng's decoder
//   - CaptureSource   (M9): frames from a capture card (not written yet)
//
// Everything after the source (frame processing, display) only talks to this interface,
// so adding Capture Mode later does not need a second pipeline.
//
// Starting/stopping: for Remote Play the connect/disconnect flow already lives in Chiaki-ng's
// StreamSession, so M1 does not duplicate it here. start()/stop() will be added when
// CaptureSource needs them (M9), once we know what a capture card really requires.

#pragma once

#include <chiaki/ffmpegdecoder.h>

#include <QString>

namespace fluxa {

// Static facts about a stream, for logging now and for smart decisions later
// (for example "Auto" frame generation needs the source fps).
struct StreamInfo
{
	QString source_name;   // shown in logs and later in the UI, e.g. "Remote Play"
	int width = 0;
	int height = 0;
	int fps = 0;           // nominal fps requested from the source
};

class InputSource
{
public:
	virtual ~InputSource() = default;

	virtual StreamInfo streamInfo() const = 0;

	// Takes the next decoded frame, or returns a frame with frame == nullptr if none is ready.
	// The caller owns the returned AVFrame and must free it (or pass it on to something that will).
	// frames_lost is set to the number of frames the source dropped before this one.
	virtual ChiakiFfmpegFrame pullFrame(int32_t *frames_lost) = 0;
};

} // namespace fluxa
