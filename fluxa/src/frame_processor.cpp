// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/frame_processor.h>
#include <fluxa/live_state.h>

#ifdef FLUXA_HAVE_RIFE
#include <fluxa/frame_gen_2x.h>
#include <QCoreApplication>
#include <QDir>
#endif

#include <chiaki/time.h>

namespace fluxa {

FrameProcessor::FrameProcessor(const StreamInfo &info)
	: info(info)
{
	output.reserve(4); // room for frame generation up to 4x later, so process() never allocates
	qCInfo(fluxaLog).noquote() << QString("[fluxa] frame processor active, source=%1 %2x%3@%4, frame generation %5 (Ctrl+G toggles)")
		.arg(info.source_name).arg(info.width).arg(info.height).arg(info.fps)
		.arg(LiveState::get().frameGenRequested() ? "on" : "off");
}

FrameProcessor::~FrameProcessor()
{
	// This session is over: nothing is generating any more
	LiveState::get().publishMode(FrameGenMode::Off);
	LiveState::get().publishFps(0.0, 0.0);
}

void FrameProcessor::startFrameGen()
{
#ifdef FLUXA_HAVE_RIFE
	const QString model_dir = QCoreApplication::applicationDirPath() + "/fluxa/models/rife-v4.6";
	if (!QDir(model_dir).exists()) {
		qCWarning(fluxaLog).noquote() << "[fluxa] frame generation: the RIFE model is missing:" << model_dir;
		framegen_failed = true;
		return;
	}
	qCInfo(fluxaLog) << "[fluxa] frame generation: loading the AI model (a short pause is normal)";
	auto gen = std::make_unique<FrameGen2x>(info);
	if (!gen->init(model_dir.toStdWString())) {
		qCWarning(fluxaLog) << "[fluxa] frame generation could not start (no Vulkan GPU or model unusable)";
		framegen_failed = true;
		return;
	}
	framegen = std::move(gen);
#else
	qCWarning(fluxaLog) << "[fluxa] frame generation is not part of this build (ncnn was not available when it was built)";
	framegen_failed = true;
#endif
}

const std::vector<ChiakiFfmpegFrame> &FrameProcessor::process(ChiakiFfmpegFrame frame)
{
	const int64_t begin_us = static_cast<int64_t>(chiaki_time_now_monotonic_us());
	LiveState &live = LiveState::get();
	stats.frameIn();
	output.clear();

	// Follow what the user asked for (hotkey / startup variable)
	const bool want = live.frameGenRequested();
	if (want != gen_active) {
		gen_active = want;
#ifdef FLUXA_HAVE_RIFE
		if (framegen)
			framegen->reset(); // clean start/stop: no frame stays held across the switch
#endif
		if (want && !framegen && !framegen_failed)
			startFrameGen();
		stats.setBypass(false);
	}

#ifdef FLUXA_HAVE_RIFE
	if (want && framegen)
		framegen->process(frame, output, stats);
	else
#endif
		output.push_back(frame); // pass-through: handed on exactly as it came in

	// Tell the overlay what is going on
	FrameGenMode mode = FrameGenMode::Off;
	if (want) {
#ifdef FLUXA_HAVE_RIFE
		mode = !framegen ? FrameGenMode::Unavailable : (framegen->inBypass() ? FrameGenMode::Paused : FrameGenMode::Active);
#else
		mode = FrameGenMode::Unavailable;
#endif
	}
	live.publishMode(mode);

	const int64_t end_us = static_cast<int64_t>(chiaki_time_now_monotonic_us());
	stats.framesOut(static_cast<unsigned>(output.size()));
	stats.processingTime(end_us - begin_us);
	stats.reportIfDue(end_us);
	return output;
}

} // namespace fluxa
