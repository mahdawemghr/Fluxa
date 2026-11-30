// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

// Fluxa frame generation: makes 2, 3 or 4 pictures out of every real frame (RIFE on Vulkan).
//
// How it works: every real frame is held back for one frame interval T. When the next real frame B
// arrives, the held frame A is released together with N-1 generated pictures that lie between A and B:
//
//   real frames:   A ................ B ................ C
//   shown (N=3):   A   a1   a2        B   b1   b2
//                  at A+T, then every T/N
//
// Timestamps move later by T plus a small, self-adjusting extra so that no picture is "late" when the
// renderer receives it. That is the price: about one frame of delay plus the processing time.
//
// Three worker threads overlap the work, so the speed is set by the slowest stage, not by the sum:
//   stage A (prepare):   GPU video frame -> CPU, YUV -> RGB (scaled down in Fast/Turbo), brightness histogram
//   stage B (generate):  RIFE for each in-between picture   <- usually the bottleneck
//   stage C (deliver):   RGB -> YUV (scaled back up), timing, hand to the sink
// The frame thread that calls submit() never waits for them: if they fall behind, the oldest waiting
// frame is dropped (and counted).
//
// Quality = the size the in-between pictures are made at: Best (the stream's own size), Fast (720p),
// Turbo (540p). The real frames are never touched and always shown at full size.
//
// Governor: if generation cannot keep up, it steps down a ladder instead of just switching off:
//   4x best -> 4x fast -> 4x turbo -> 3x best -> ... -> 2x turbo -> pass-through
// and steps back up after a while when there is headroom. At start, a short speed check of this GPU
// (about 0.2 s, once) picks the first step that should fit, so there is no stutter while it finds out.
//
// Smart parts: scene cuts get no in-between pictures (they would only be a ghost image); lost or
// recovered frames never get interpolated across.
//
// Only 8-bit 4:2:0 video (NV12 / YUV420P) is handled. Anything else passes through unchanged.

#pragma once

#include <fluxa/frame_stats.h>
#include <fluxa/input_source.h>
#include <fluxa/rife_interpolator.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct AVFrame;
struct SwsContext;

namespace fluxa {

class FrameGen
{
public:
	// Called from a worker thread for every picture to display, in display order. Takes ownership of
	// frame.frame. `frames_lost` is how many source frames were lost since the previous call (usually 0).
	using Sink = std::function<void(ChiakiFfmpegFrame frame, int32_t frames_lost)>;

	FrameGen(const StreamInfo &info, Sink sink, FrameStats &stats);
	~FrameGen(); // stops the threads and frees everything still queued

	// Loads the AI model, measures this GPU once if that has not been done, and starts the worker
	// threads. False if the GPU or the model is unusable; then the object must not be used.
	bool init(const std::wstring &model_dir);

	// Hands a real frame to the pipeline (takes ownership). Never blocks for long.
	void submit(ChiakiFfmpegFrame frame, int32_t frames_lost);

	// Throws away everything queued or held (the frames are freed) and forgets the timing state.
	// Call when frame generation is switched on or off.
	void reset();

	// True while the governor has stepped all the way down (frames pass through untouched).
	bool inBypass() const { return bypass.load(); }

	// True when nothing is queued or being worked on (for tests).
	bool idle() const;

	// Milliseconds for one generated picture at the stream's size, 720p and 540p (this GPU, measured now)
	struct Speed { double native_ms = 0, ms720 = 0, ms540 = 0; };
	static Speed measureSpeed(RifeInterpolator &rife, int width, int height);

private:
	using Histogram = std::array<uint32_t, 64>; // brightness histogram, for scene-cut detection

	// What a generated picture must copy from the real frames around it (kept as plain values, because
	// the real frame itself has already been handed on by the time the picture is made)
	struct Props
	{
		int format = 0, width = 0, height = 0;
		int range = 0, colorspace = 0, primaries = 0, trc = 0, chroma = 0;
		int sar_num = 0, sar_den = 1;
	};

	// A real frame travelling through stages A and B
	struct Item
	{
		enum class Kind { Normal, Pass, Recovered };
		ChiakiFfmpegFrame frame{nullptr, 0.0, 0.0, false};
		Kind kind = Kind::Normal;
		int32_t lost = 0;               // source frames lost just before this one
		bool dropped_before = false;    // the pipeline itself dropped a frame just before this one
		uint64_t epoch = 0;
		Props props;
		int gen_w = 0, gen_h = 0;       // size of `bgr` (the generation size)
		std::vector<uint8_t> bgr;       // the frame as BGR24, for the AI model
		Histogram hist{};
	};

	// A picture on its way out (stage B -> C): either a real frame, or a generated one still to be converted
	struct Task
	{
		enum class Kind { Frame, Mid };
		Kind kind = Kind::Frame;
		AVFrame *frame = nullptr;       // Frame: the real frame to hand on
		std::vector<uint8_t> bgr;       // Mid: the generated picture as BGR24
		int gen_w = 0, gen_h = 0;
		Props props;
		double base_pts = 0, duration = 0, interval_hint = 0;
		bool recovered = false;
		int32_t lost = 0;
		bool track = true;              // takes part in the timing buffer (false: untouched pass-through in bypass)
		uint64_t epoch = 0;
	};

	struct Level
	{
		int multiplier;
		int scale;                      // generation height; 0 = the stream's own size
	};

	// stage A
	void prepareLoop();
	void prepare(Item &item);
	bool toSoftware(ChiakiFfmpegFrame &frame);
	bool supported(const AVFrame *frame) const;
	bool toBgr(const AVFrame *frame, int gen_w, int gen_h, std::vector<uint8_t> &bgr);
	static void lumaHistogram(const AVFrame *frame, Histogram &hist);
	static double histogramDistance(const Histogram &a, const Histogram &b); // 0 = identical, 1 = nothing in common

	// stage B
	void generateLoop();
	void handle(Item &&cur);
	void generateBetween(const Item &cur, int multiplier, double interval);
	void queueFrame(AVFrame *frame, double base_pts, double duration, bool recovered, int32_t lost, bool track, double interval_hint, uint64_t item_epoch);
	void emitHeld(double interval, double duration);
	void emitPass(Item &item);
	void replaceHeld(Item &&cur);
	void resetState();                         // forget held frame and timing

	// stage C
	void deliverLoop();
	AVFrame *fromBgr(const std::vector<uint8_t> &bgr, int gen_w, int gen_h, const Props &like);
	void deliver(AVFrame *frame, const Task &task);

	// ladder and governor (stage B)
	void updateRequest(double interval);
	int pickMultiplier(double interval) const;
	void buildLadder(int multiplier, int min_quality, double interval);
	double estimateBusyMs(const Level &level) const;
	void governor(int64_t busy_us, double interval, int64_t now_us);
	void publish(int64_t busy_us, double interval);
	void freeItem(Item &item);
	static void freeTask(Task &task);

	// queues and recycled buffers
	bool popInbox(Item &out);
	bool pushReady(Item &&item);
	bool popReady(Item &out);
	bool pushTask(Task &&task);
	bool popTask(Task &out);
	std::vector<uint8_t> takeBuffer(size_t size);
	void giveBuffer(std::vector<uint8_t> &&buffer);

	StreamInfo info;
	Sink sink;
	FrameStats &stats;
	RifeInterpolator rife;

	std::thread prepare_thread;
	std::thread generate_thread;
	std::thread deliver_thread;
	std::atomic<bool> stopping{false};
	std::atomic<uint64_t> epoch{1};

	mutable std::mutex mutex;                  // protects the queues and the busy flags
	std::condition_variable inbox_cv, ready_cv, space_cv, tasks_cv, tasks_space_cv;
	std::deque<Item> inbox;                    // from the frame thread, at most kInboxMax
	std::deque<Item> ready;                    // prepared, at most kReadyMax
	std::deque<Task> tasks;                    // pictures waiting for stage C
	bool prepare_busy = false;
	bool generate_busy = false;
	bool deliver_busy = false;

	std::mutex pool_mutex;
	std::vector<std::vector<uint8_t>> pool;    // recycled picture buffers (avoids allocating megabytes per frame)

	// shared between the stages
	std::atomic<bool> bypass{false};           // governor: pass frames through
	std::atomic<int> gen_height{0};            // stage A makes the AI's input at this height (0 = native); follows the level

	// stage A state (only used by the prepare thread)
	SwsContext *sws_in = nullptr;
	int sws_in_key[5] = {};
	bool logged_unsupported = false;

	// stage B state (only used by the generate thread)
	Item held;
	double last_interval = 0.0;                // seconds between the last two real frames
	double interval_ema = 0.0;                 // smoothed, for Auto
	uint64_t b_epoch = 0;                      // the reset generation stage B is working in
	std::vector<Level> levels;
	int level_index = 0;
	int ladder_for_multiplier = -1;            // what the ladder was built for
	int ladder_min_quality = -1;
	int governor_warmup = 10;
	int governor_window = 0;
	int governor_slow = 0;
	int64_t governor_busy_sum_us = 0;
	std::atomic<uint32_t> input_drops{0};      // frames dropped at the inbox since the last governor check
	int64_t next_step_up_us = 0;
	int64_t step_up_wait_us = 8 * 1000000;
	int64_t last_step_up_us = 0;
	int bypass_level = 0;
	int64_t bypass_until_us = 0;
	int last_published_load = 0;

	// stage C state (only used by the deliver thread)
	SwsContext *sws_out = nullptr;
	int sws_out_key[5] = {};
	uint64_t c_epoch = 0;
	bool anchor_set = false;                   // timing: the first delivered picture defines the clock
	int64_t anchor_deliver_us = 0;
	double anchor_pts = 0.0;
	double extra = 0.0;                        // seconds added to every timestamp (grows when pictures arrive late)
	double last_out_pts = -1.0;                // timestamps handed on are strictly increasing
};

} // namespace fluxa
