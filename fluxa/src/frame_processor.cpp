// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/frame_processor.h>
#include <fluxa/live_state.h>

#ifdef FLUXA_HAVE_RIFE
#include <fluxa/frame_gen.h>
#include <QCoreApplication>
#include <QDir>
#endif

#include <chiaki/time.h>

#include <chrono>
#include <thread>

namespace fluxa {

FrameProcessor::FrameProcessor(const StreamInfo &info, Sink sink)
	: info(info)
	, sink(std::move(sink))
{
	qCInfo(fluxaLog).noquote() << QString("[fluxa] frame processor active, source=%1 %2x%3@%4, frame generation %5 (Ctrl+G toggles)")
		.arg(info.source_name).arg(info.width).arg(info.height).arg(info.fps)
		.arg(LiveState::get().frameGenRequested() ? "on" : "off");
}

FrameProcessor::~FrameProcessor()
{
	framegen.reset(); // stops the worker threads first: they call the sink
	// This session is over: nothing is generating any more
	LiveState::get().publishMode(FrameGenMode::Off);
	LiveState::get().publishFps(0.0, 0.0);
	LiveState::get().publishGeneration(1, false, 0);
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
	auto gen = std::make_unique<FrameGen>(info, sink, stats);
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

void FrameProcessor::process(ChiakiFfmpegFrame frame, int32_t frames_lost)
{
	LiveState &live = LiveState::get();
	stats.frameIn();

	// Follow what the user asked for (hotkey / menu / startup variable)
	const bool want = live.frameGenRequested();
	if (want != gen_active) {
		gen_active = want;
#ifdef FLUXA_HAVE_RIFE
		if (framegen) {
			framegen->reset(); // clean start or stop: nothing stays held or queued across the switch
			// Let a picture that is being finished leave first, so pictures never overtake each other
			const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(100);
			while (!framegen->idle() && std::chrono::steady_clock::now() < deadline)
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
#endif
		if (want && !framegen && !framegen_failed)
			startFrameGen();
		stats.setBypass(false);
	}

#ifdef FLUXA_HAVE_RIFE
	if (want && framegen) {
		framegen->submit(frame, frames_lost); // the pictures reach the sink from the generator's threads
	} else
#endif
	{
		sink(frame, frames_lost); // pass-through: handed on exactly as it came in, at once
		stats.framesOut(1);
	}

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
	if (!want || !framegen)
		live.publishGeneration(1, false, 0);
	stats.reportIfDue(static_cast<int64_t>(chiaki_time_now_monotonic_us()));
}

} // namespace fluxa
