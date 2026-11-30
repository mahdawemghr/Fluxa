// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa: frame counters. Counts frames going into and out of the frame processor and how long
// the stages take, and writes one log line per second:
//   [fluxa] in=60.0fps out=180.0fps proc_avg=9000us proc_max=14000us | stages(ms avg): dl=0.9 conv_in=1.1 rife=5.4 conv_out=1.9 | 3x fast load=58%
//
// Thread-safe: the pipeline stages report from different threads.

#pragma once

#include <QLoggingCategory>

#include <cstdint>
#include <mutex>

Q_DECLARE_LOGGING_CATEGORY(fluxaLog)

namespace fluxa {

enum class Stage
{
	Download,    // GPU video frame -> CPU memory
	ConvertIn,   // YUV -> RGB for the AI model (and scaling to the generation size)
	Rife,        // the AI model itself (includes copies to/from the GPU)
	ConvertOut,  // RGB -> YUV for display (and scaling back up)
	Count
};

class FrameStats
{
public:
	// Call once per frame that enters the processor.
	void frameIn() { std::lock_guard<std::mutex> l(mutex); ++in_count; }
	// Call with the number of frames that left the processor.
	void framesOut(unsigned count) { std::lock_guard<std::mutex> l(mutex); out_count += count; }
	// Call with how long the processor was busy for one input frame.
	void processingTime(int64_t us);
	// Optional per-stage timing (only reported if used).
	void stageTime(Stage stage, int64_t us);
	// A scene cut was detected (no generated frame for it).
	void sceneCut() { std::lock_guard<std::mutex> l(mutex); ++cut_count; }
	// Frames were dropped because the generator could not keep up.
	void dropped(unsigned count) { std::lock_guard<std::mutex> l(mutex); drop_count += count; }
	// Frame generation is switched off because it could not keep up (shown in the log line).
	void setBypass(bool on) { std::lock_guard<std::mutex> l(mutex); bypass = on; }
	// What the generator is using now, for the log line, e.g. "3x fast load=58%"
	void setDescription(const QString &text);

	// Logs and resets the counters if at least one second has passed since the last report.
	void reportIfDue(int64_t now_us);

private:
	static constexpr int kStages = static_cast<int>(Stage::Count);

	std::mutex mutex;
	int64_t window_start_us = 0;
	unsigned in_count = 0;
	unsigned out_count = 0;
	unsigned cut_count = 0;
	unsigned drop_count = 0;
	bool bypass = false;
	QString description;
	int64_t proc_total_us = 0;
	int64_t proc_max_us = 0;
	unsigned proc_count = 0;
	int64_t stage_total_us[kStages] = {};
	unsigned stage_count[kStages] = {};
};

} // namespace fluxa
