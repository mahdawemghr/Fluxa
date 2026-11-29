// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: Remote Play as an InputSource. A thin adapter over Chiaki-ng's StreamSession: it does
// not change how streaming works, it only gives the existing decoder the InputSource shape.

#pragma once

#include <fluxa/input_source.h>

class StreamSession;

namespace fluxa {

class RemotePlaySource : public InputSource
{
public:
	// `session` must outlive this object (it is not owned).
	RemotePlaySource(StreamSession *session, const StreamInfo &info);

	StreamInfo streamInfo() const override { return info; }
	ChiakiFfmpegFrame pullFrame(int32_t *frames_lost) override;

private:
	StreamSession *session;
	StreamInfo info;
};

} // namespace fluxa
