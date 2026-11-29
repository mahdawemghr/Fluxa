// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: frame counters. Counts frames going into and out of the frame processor and how long
// the processor takes, and writes one log line per second:
//   [fluxa] in=60.0fps out=60.0fps proc_avg=2us proc_max=9us
// When frame generation runs, the line also lists the average time of each stage in milliseconds:
//   ... | dl=1.2 conv_in=3.4 rife=11.0 conv_out=4.0

#pragma once

#include <QLoggingCategory>

#include <cstdint>

Q_DECLARE_LOGGING_CATEGORY(fluxaLog)

namespace fluxa {

enum class Stage
{
	Download,    // GPU video frame -> CPU memory
	ConvertIn,   // YUV -> RGB for the AI model
	Rife,        // the AI model itself (includes copies to/from the GPU)
	ConvertOut,  // RGB -> YUV for display
	Count
};

class FrameStats
{
public:
	// Call once per frame that enters the processor.
	void frameIn() { ++in_count; }
	// Call with the number of frames that left the processor for that input frame.
	void framesOut(unsigned count) { out_count += count; }
	// Call with how long the processor took for that input frame.
	void processingTime(int64_t us);
	// Optional per-stage timing (only reported if used).
	void stageTime(Stage stage, int64_t us);
	// A scene cut was detected (no generated frame for it).
	void sceneCut() { ++cut_count; }
	// Frame generation is switched off because it could not keep up (shown in the log line).
	void setBypass(bool on) { bypass = on; }

	// Logs and resets the counters if at least one second has passed since the last report.
	void reportIfDue(int64_t now_us);

private:
	static constexpr int kStages = static_cast<int>(Stage::Count);

	int64_t window_start_us = 0;
	unsigned in_count = 0;
	unsigned out_count = 0;
	unsigned cut_count = 0;
	bool bypass = false;
	int64_t proc_total_us = 0;
	int64_t proc_max_us = 0;
	int64_t stage_total_us[kStages] = {};
	unsigned stage_count[kStages] = {};
};

} // namespace fluxa

