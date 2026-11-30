// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/live_state.h>
#include <fluxa/frame_stats.h>

#include <QtGlobal>

namespace fluxa {

LiveState::LiveState()
{
	// FLUXA_FRAMEGEN=2x / 3x / 4x / auto turns frame generation on at startup
	const QString env = qEnvironmentVariable("FLUXA_FRAMEGEN").toLower();
	if (env == QLatin1String("2x") || env == QLatin1String("3x") || env == QLatin1String("4x") || env == QLatin1String("auto")) {
		requested.store(true);
		multiplier_request.store(env == QLatin1String("auto") ? 0 : env.left(1).toInt());
	}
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

void LiveState::setMultiplierRequest(int multiplier)
{
	if (multiplier != 0 && (multiplier < 2 || multiplier > 4))
		multiplier = 2;
	multiplier_request.store(multiplier, std::memory_order_relaxed);
}

void LiveState::publishFps(double in, double out)
{
	fps_in_x10.store(static_cast<int>(in * 10.0 + 0.5), std::memory_order_relaxed);
	fps_out_x10.store(static_cast<int>(out * 10.0 + 0.5), std::memory_order_relaxed);
}

void LiveState::publishGeneration(int multiplier, int scale_height, int load)
{
	effective_multiplier.store(multiplier, std::memory_order_relaxed);
	effective_scale.store(scale_height, std::memory_order_relaxed);
	load_percent.store(load, std::memory_order_relaxed);
}

void LiveState::setRifeBenchmark(double ms_native, double ms720, double ms540)
{
	rife_native_x100.store(static_cast<int>(ms_native * 100.0 + 0.5), std::memory_order_relaxed);
	rife_720_x100.store(static_cast<int>(ms720 * 100.0 + 0.5), std::memory_order_relaxed);
	rife_540_x100.store(static_cast<int>(ms540 * 100.0 + 0.5), std::memory_order_relaxed);
}

void LiveState::setSharpening(double value)
{
	sharpening_x1000.store(static_cast<int>((value < 0.0 ? 0.0 : (value > 1.0 ? 1.0 : value)) * 1000.0 + 0.5), std::memory_order_relaxed);
}

void LiveState::setSceneCutThreshold(double value)
{
	scene_cut_x1000.store(static_cast<int>((value < 0.1 ? 0.1 : (value > 0.9 ? 0.9 : value)) * 1000.0 + 0.5), std::memory_order_relaxed);
}

} // namespace fluxa
