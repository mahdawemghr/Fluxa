// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/remote_play_source.h>

#include <streamsession.h>

namespace fluxa {

RemotePlaySource::RemotePlaySource(StreamSession *session, const StreamInfo &info)
	: session(session), info(info)
{
}

ChiakiFfmpegFrame RemotePlaySource::pullFrame(int32_t *frames_lost)
{
	ChiakiFfmpegDecoder *decoder = session->GetFfmpegDecoder();
	if (!decoder) {
		// Same "no frame" answer as an empty decoder: the caller already handles it.
		*frames_lost = 0;
		return ChiakiFfmpegFrame{nullptr, 0.0, 0.0, false};
	}
	return chiaki_ffmpeg_decoder_pull_frame(decoder, frames_lost);
}

} // namespace fluxa
