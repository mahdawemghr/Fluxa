// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/live_state.h>
#include <fluxa/frame_stats.h>

#include <QtGlobal>

namespace fluxa {

LiveState::LiveState()
{
	requested.store(qEnvironmentVariable("FLUXA_FRAMEGEN") == QLatin1String("2x"));
}

LiveState &LiveState::get()
{
	static LiveState instance;
	return instance;
}

void LiveState::setFrameGenRequested(bool on)
{
	if (requested.exchange(on) != on)
		qCInfo(fluxaLog) << "[fluxa] frame generation" << (on ? "turned ON" : "turned OFF");
}

bool LiveState::toggleFrameGen()
{
	const bool now = !requested.load();
	setFrameGenRequested(now);
	return now;
}

void LiveState::setSharpening(double value)
{
	sharpening_x1000.store(static_cast<int>((value < 0.0 ? 0.0 : (value > 1.0 ? 1.0 : value)) * 1000.0 + 0.5), std::memory_order_relaxed);
}

void LiveState::setSceneCutThreshold(double value)
{
	scene_cut_x1000.store(static_cast<int>((value < 0.1 ? 0.1 : (value > 0.9 ? 0.9 : value)) * 1000.0 + 0.5), std::memory_order_relaxed);
}

void LiveState::publishFps(double in, double out)
{
	fps_in_x10.store(static_cast<int>(in * 10.0 + 0.5), std::memory_order_relaxed);
	fps_out_x10.store(static_cast<int>(out * 10.0 + 0.5), std::memory_order_relaxed);
}

} // namespace fluxa

