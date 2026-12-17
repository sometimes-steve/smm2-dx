// Frame-time and memory history, the benchmark capture and the numbers the Debug page and the performance report show (dx-23).
//
// What is measured: the time between two presented game frames (the "period") and how much of it the presenting thread was busy, not
// blocked in a wait or a sleep (the "busy" time). Both come from the frame pacing code (nvn/vulkan/exec.c vk_pace_frame), which already
// measures them for every frame, so recording them costs a few stores a frame and cannot be switched off. Frames that frame generation
// adds in between are not part of the history: they are counted apart (g_fg_generated). GPU time per frame is not measured here.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { PERF_COMPILE = 1, PERF_PACED30 = 2 };  // PERF_COMPILE: a shader or pipeline finished compiling since the frame before; PERF_PACED30: the game was in its 30 fps mode

typedef struct {
    float period_ms;  // since the frame before
    float busy_ms;    // the part of it the presenting thread was working (not waiting)
    uint8_t flags;
} PerfSample;

typedef struct {
    uint16_t fps;     // frames presented that second
    uint32_t mem_mb;  // this program's memory
} PerfSecond;

// Render thread, once per presented frame (vk_pace_frame). busy_ns: 0 when it could not be told (the first frame).
void perf_frame(uint64_t period_ns, uint64_t busy_ns, bool paced30);
// Any thread: a shader or pipeline finished compiling.
void perf_compile_done(void);

// The last `max` frames, oldest first (UI thread); returns how many. perf_seconds: the last `max` seconds, oldest first.
uint32_t perf_recent(PerfSample *out, uint32_t max);
uint32_t perf_seconds(PerfSecond *out, uint32_t max);

typedef struct {
    uint32_t frames;
    double seconds;       // the frames' periods added up
    double fps_avg, fps_low1;           // low1: the frame rate of the slowest 1% of frames
    double ft_avg, ft_p50, ft_p95, ft_p99, ft_max;  // frame time, ms
    double busy_avg, busy_p95;          // ms
    uint32_t over20, over33, over50;    // frames longer than 20 / 33.4 / 50 ms
    uint32_t spikes;                    // frames longer than 1.5 x the median (and 5 ms more): hitches
    uint32_t spikes_compile;            // of those, frames in which a shader finished compiling
    uint32_t compile_frames;
    uint32_t paced30;                   // frames in the game's 30 fps mode
} PerfStats;

// The numbers of a run of frames (any order of calls; s may be NULL when n is 0)
void perf_stats_of(const PerfSample *s, uint32_t n, PerfStats *out);

// ---- the benchmark: a bounded capture of play
enum { PERF_IDLE = 0, PERF_RUNNING = 1, PERF_DONE = 2 };
enum { PERF_COLD_SECONDS = 10 };  // the first seconds of a capture are reported apart (shaders are still being made)

typedef struct {
    const PerfSample *s;  // the capture's frames, or the live history's end
    uint32_t n;
    bool captured;        // a benchmark run (false: the last stretch of play)
    double wanted_s;      // the length asked for
    uint32_t mem_start_mb, mem_end_mb, mem_peak_mb;
    uint64_t fg_real, fg_generated;  // frames drawn by the game / added by frame generation during it
    uint32_t compiles;                // shaders and pipelines finished during it
    char where[64];                   // the game's own name for where the player was when it started
} PerfRun;

void perf_capture_start(double seconds);  // UI thread
void perf_capture_cancel(void);
int perf_capture_state(double *elapsed, double *total);
bool perf_capture_finished_once(void);    // true once after a capture ended (the menu says so)
// The finished capture, or (none: false) the last stretch of play (up to 60 s) in `buf` (PERF_LIVE_MAX frames). The result is valid until the next call.
enum { PERF_LIVE_MAX = 8192 };
bool perf_capture_result(PerfRun *out);
void perf_live_run(PerfRun *out, PerfSample *buf);

// Plain-text hints from the numbers: what they suggest and what they cannot show. Returns how many lines were written (at most max).
int perf_hints(const PerfRun *run, const PerfStats *all, const PerfStats *cold, const PerfStats *warm, char out[][240], int max);
