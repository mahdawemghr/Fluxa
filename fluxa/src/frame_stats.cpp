// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <fluxa/frame_stats.h>
#include <fluxa/live_state.h>

#include <algorithm>

// Info level on purpose: the line must show up in normal logs, not only with verbose debugging on.
Q_LOGGING_CATEGORY(fluxaLog, "fluxa", QtInfoMsg)

namespace fluxa {

void FrameStats::processingTime(int64_t us)
{
	proc_total_us += us;
	proc_max_us = std::max(proc_max_us, us);
}

void FrameStats::stageTime(Stage stage, int64_t us)
{
	const int i = static_cast<int>(stage);
	stage_total_us[i] += us;
	++stage_count[i];
}

void FrameStats::reportIfDue(int64_t now_us)
{
	if (window_start_us == 0) {
		window_start_us = now_us;
		return;
	}
	const int64_t elapsed_us = now_us - window_start_us;
	if (elapsed_us < 1000000)
		return;

	const double seconds = static_cast<double>(elapsed_us) / 1e6;
	LiveState::get().publishFps(in_count / seconds, out_count / seconds);
	const int64_t proc_avg_us = in_count ? proc_total_us / in_count : 0;
	QString line = QString("[fluxa] in=%1fps out=%2fps proc_avg=%3us proc_max=%4us")
		.arg(in_count / seconds, 0, 'f', 1)
		.arg(out_count / seconds, 0, 'f', 1)
		.arg(proc_avg_us)
		.arg(proc_max_us);

	static const char *const names[kStages] = {"dl", "conv_in", "rife", "conv_out"};
	QString stages;
	for (int i = 0; i < kStages; ++i) {
		if (!stage_count[i])
			continue;
		stages += QString(" %1=%2").arg(names[i]).arg(stage_total_us[i] / 1000.0 / stage_count[i], 0, 'f', 1);
	}
	if (!stages.isEmpty())
		line += " | stages(ms avg):" + stages;
	if (cut_count)
		line += QString(" cuts=%1").arg(cut_count);
	if (bypass)
		line += " BYPASS(too slow)";
	qCInfo(fluxaLog).noquote() << line;

	window_start_us = now_us;
	in_count = 0;
	out_count = 0;
	cut_count = 0;
	proc_total_us = 0;
	proc_max_us = 0;
	for (int i = 0; i < kStages; ++i) {
		stage_total_us[i] = 0;
		stage_count[i] = 0;
	}
}

} // namespace fluxa


