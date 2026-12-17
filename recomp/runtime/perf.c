// Frame-time and memory history, the benchmark capture and the statistics (see perf.h). dx-23.
#include "perf.h"

#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"

extern uint64_t g_fg_real, g_fg_generated;  // nvn/framegen.h
extern const char *game_level_name(void);   // nvn/vulkan/device.c

#define RING 8192  // frames kept: over two minutes at 60 fps
#define SECS 300   // seconds kept: five minutes
#define CAP_MAX 40000  // a capture's frames at most (120 s of 240 fps, with room)

static PerfSample g_ring[RING];
static _Atomic uint64_t g_head;  // frames recorded so far
static PerfSecond g_secs[SECS];
static _Atomic uint64_t g_sec_head;
static _Atomic uint32_t g_compiles;

static uint64_t g_sec_start_ns;
static uint32_t g_sec_frames;

static struct {
    _Atomic int state;
    _Atomic uint32_t n;
    PerfSample *buf;
    double wanted_s, elapsed_s;
    uint32_t mem_start, mem_end, mem_peak;
    uint64_t fg_real0, fg_gen0, fg_real1, fg_gen1;
    uint32_t compiles0, compiles1;
    char where[64];
    bool finished_unseen;
} g_cap;

void perf_compile_done(void) { atomic_fetch_add_explicit(&g_compiles, 1, memory_order_relaxed); }

static void cap_finish(void) {
    g_cap.fg_real1 = g_fg_real, g_cap.fg_gen1 = g_fg_generated;
    g_cap.compiles1 = atomic_load(&g_compiles);
    g_cap.finished_unseen = true;
    atomic_store(&g_cap.state, PERF_DONE);
}

void perf_frame(uint64_t period_ns, uint64_t busy_ns, bool paced30) {
    static uint32_t seen;
    uint32_t c = atomic_load_explicit(&g_compiles, memory_order_relaxed);
    PerfSample s = {(float)(period_ns / 1e6), (float)(busy_ns / 1e6), (uint8_t)((c != seen ? PERF_COMPILE : 0) | (paced30 ? PERF_PACED30 : 0))};
    seen = c;
    uint64_t h = atomic_load_explicit(&g_head, memory_order_relaxed);
    g_ring[h % RING] = s;
    atomic_store_explicit(&g_head, h + 1, memory_order_release);

    if (atomic_load(&g_cap.state) == PERF_RUNNING) {
        uint32_t n = atomic_load(&g_cap.n);
        if (n < CAP_MAX) g_cap.buf[n] = s, atomic_store(&g_cap.n, n + 1);
        g_cap.elapsed_s += period_ns / 1e9;
        if (g_cap.elapsed_s >= g_cap.wanted_s || n + 1 >= CAP_MAX) cap_finish();
    }

    // the per-second history: the frames of the second and the memory at its end
    uint64_t now = plat_now_ns();
    if (!g_sec_start_ns) g_sec_start_ns = now;
    g_sec_frames++;
    if (now - g_sec_start_ns >= 1000000000ull) {
        uint64_t left;
        PerfSecond ps;
        double fps = g_sec_frames * 1e9 / (double)(now - g_sec_start_ns);
        ps.fps = (uint16_t)(fps > 65535 ? 65535 : fps + 0.5);
        ps.mem_mb = (uint32_t)(plat_memory_used(&left) >> 20);
        uint64_t sh = atomic_load_explicit(&g_sec_head, memory_order_relaxed);
        g_secs[sh % SECS] = ps;
        atomic_store_explicit(&g_sec_head, sh + 1, memory_order_release);
        g_sec_start_ns = now, g_sec_frames = 0;
        if (atomic_load(&g_cap.state) == PERF_RUNNING) {
            g_cap.mem_end = ps.mem_mb;
            if (ps.mem_mb > g_cap.mem_peak) g_cap.mem_peak = ps.mem_mb;
        }
    }
}

uint32_t perf_recent(PerfSample *out, uint32_t max) {
    uint64_t h = atomic_load_explicit(&g_head, memory_order_acquire);
    uint32_t n = h < RING ? (uint32_t)h : RING;
    if (n > max) n = max;
    for (uint32_t i = 0; i < n; i++) out[i] = g_ring[(h - n + i) % RING];
    return n;
}

uint32_t perf_seconds(PerfSecond *out, uint32_t max) {
    uint64_t h = atomic_load_explicit(&g_sec_head, memory_order_acquire);
    uint32_t n = h < SECS ? (uint32_t)h : SECS;
    if (n > max) n = max;
    for (uint32_t i = 0; i < n; i++) out[i] = g_secs[(h - n + i) % SECS];
    return n;
}

static int cmp_f(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

static double pct(const float *sorted, uint32_t n, double p) {  // nearest rank
    if (!n) return 0;
    uint32_t i = (uint32_t)ceil(p * n);
    if (i < 1) i = 1;
    if (i > n) i = n;
    return sorted[i - 1];
}

void perf_stats_of(const PerfSample *s, uint32_t n, PerfStats *o) {
    memset(o, 0, sizeof *o);
    if (!n) return;
    float *per = malloc(n * sizeof *per), *bz = malloc(n * sizeof *bz);
    if (!per || !bz) { free(per); free(bz); return; }
    double sum = 0, bsum = 0;
    for (uint32_t i = 0; i < n; i++) {
        per[i] = s[i].period_ms, bz[i] = s[i].busy_ms;
        sum += s[i].period_ms, bsum += s[i].busy_ms;
        o->over20 += s[i].period_ms > 20.0f, o->over33 += s[i].period_ms > 33.4f, o->over50 += s[i].period_ms > 50.0f;
        o->compile_frames += (s[i].flags & PERF_COMPILE) != 0;
        o->paced30 += (s[i].flags & PERF_PACED30) != 0;
    }
    qsort(per, n, sizeof *per, cmp_f);
    qsort(bz, n, sizeof *bz, cmp_f);
    o->frames = n, o->seconds = sum / 1000.0;
    o->ft_avg = sum / n, o->fps_avg = sum > 0 ? n * 1000.0 / sum : 0;
    o->ft_p50 = pct(per, n, 0.50), o->ft_p95 = pct(per, n, 0.95), o->ft_p99 = pct(per, n, 0.99), o->ft_max = per[n - 1];
    o->busy_avg = bsum / n, o->busy_p95 = pct(bz, n, 0.95);
    uint32_t k = (uint32_t)ceil(n * 0.01);  // the slowest 1%
    if (k < 1) k = 1;
    double worst = 0;
    for (uint32_t i = n - k; i < n; i++) worst += per[i];
    o->fps_low1 = worst > 0 ? 1000.0 * k / worst : 0;
    double limit = o->ft_p50 * 1.5, extra = o->ft_p50 + 5.0;
    if (limit < extra) limit = extra;
    for (uint32_t i = 0; i < n; i++)
        if (s[i].period_ms > limit) {
            o->spikes++;
            o->spikes_compile += (s[i].flags & PERF_COMPILE) != 0;
        }
    free(per);
    free(bz);
}

// ---- the benchmark
void perf_capture_start(double seconds) {
    if (atomic_load(&g_cap.state) == PERF_RUNNING) return;
    if (!g_cap.buf) g_cap.buf = malloc(CAP_MAX * sizeof *g_cap.buf);
    if (!g_cap.buf) return;
    uint64_t left;
    g_cap.wanted_s = seconds, g_cap.elapsed_s = 0;
    g_cap.mem_start = g_cap.mem_end = g_cap.mem_peak = (uint32_t)(plat_memory_used(&left) >> 20);
    g_cap.fg_real0 = g_fg_real, g_cap.fg_gen0 = g_fg_generated, g_cap.compiles0 = atomic_load(&g_compiles);
    const char *w = game_level_name();
    snprintf(g_cap.where, sizeof g_cap.where, "%s", w && *w ? w : "(unknown)");
    g_cap.finished_unseen = false;
    atomic_store(&g_cap.n, 0);
    atomic_store(&g_cap.state, PERF_RUNNING);
}

void perf_capture_cancel(void) {
    if (atomic_load(&g_cap.state) == PERF_RUNNING) atomic_store(&g_cap.state, PERF_IDLE);
}

int perf_capture_state(double *elapsed, double *total) {
    if (elapsed) *elapsed = g_cap.elapsed_s;
    if (total) *total = g_cap.wanted_s;
    return atomic_load(&g_cap.state);
}

bool perf_capture_finished_once(void) {
    if (atomic_load(&g_cap.state) == PERF_DONE && g_cap.finished_unseen) {
        g_cap.finished_unseen = false;
        return true;
    }
    return false;
}

bool perf_capture_result(PerfRun *o) {
    if (atomic_load(&g_cap.state) != PERF_DONE) return false;
    memset(o, 0, sizeof *o);
    o->s = g_cap.buf, o->n = atomic_load(&g_cap.n), o->captured = true, o->wanted_s = g_cap.wanted_s;
    o->mem_start_mb = g_cap.mem_start, o->mem_end_mb = g_cap.mem_end, o->mem_peak_mb = g_cap.mem_peak;
    o->fg_real = g_cap.fg_real1 - g_cap.fg_real0, o->fg_generated = g_cap.fg_gen1 - g_cap.fg_gen0;
    o->compiles = g_cap.compiles1 - g_cap.compiles0;
    snprintf(o->where, sizeof o->where, "%s", g_cap.where);
    return true;
}

void perf_live_run(PerfRun *o, PerfSample *buf) {
    memset(o, 0, sizeof *o);
    uint32_t n = perf_recent(buf, PERF_LIVE_MAX), keep = 0;
    double t = 0;
    while (keep < n && t < 60000.0) t += buf[n - 1 - keep].period_ms, keep++;  // the last 60 s at most
    memmove(buf, buf + (n - keep), keep * sizeof *buf);
    o->s = buf, o->n = keep, o->wanted_s = t / 1000.0;
    PerfSecond ps[SECS];
    uint32_t ns = perf_seconds(ps, SECS);
    if (ns) {
        o->mem_end_mb = ps[ns - 1].mem_mb;
        o->mem_start_mb = ps[ns > 60 ? ns - 60 : 0].mem_mb;
        for (uint32_t i = ns > 60 ? ns - 60 : 0; i < ns; i++) if (ps[i].mem_mb > o->mem_peak_mb) o->mem_peak_mb = ps[i].mem_mb;
    }
    const char *w = game_level_name();
    snprintf(o->where, sizeof o->where, "%s", w && *w ? w : "(unknown)");
}

// ---- hints
int perf_hints(const PerfRun *run, const PerfStats *all, const PerfStats *cold, const PerfStats *warm, char out[][240], int max) {
    int k = 0;
#define HINT(...) do { if (k < max) snprintf(out[k++], 240, __VA_ARGS__); } while (0)
    if (all->frames < 120) {
        HINT("Too few frames (%u) to say anything: play for a while with the benchmark running.", all->frames);
        return k;
    }
    const PerfStats *s = warm && warm->frames >= 120 ? warm : all;  // the steady part when there is one
    const char *what = s == warm ? "after the first seconds" : "over the run";
    if (all->paced30 * 10 > all->frames)
        HINT("The game spent %.0f%% of the run in its own 30 fps mode, which it takes when frames do not fit in 60 fps. The cause to look for is whatever made the frames slow.",
             100.0 * all->paced30 / all->frames);
    if (s->spikes && s->spikes_compile * 2 >= s->spikes)
        HINT("%u of %u hitches (%s) fall in frames where a shader finished compiling. That is the usual cause of stutter on a new install: it fades as the shader cache fills (Video > Shaders can prepare them ahead).",
             s->spikes_compile, s->spikes, what);
    if (cold && warm && cold->frames >= 120 && warm->frames >= 120 && cold->ft_p99 > warm->ft_p99 * 1.5 && cold->ft_p99 > 25.0)
        HINT("The first %d seconds were rougher than the rest (99th percentile %.1f ms against %.1f ms): first-use costs such as shader compiles, not steady slowness.", PERF_COLD_SECONDS, cold->ft_p99, warm->ft_p99);
    if (s->busy_avg > 13.5 && s->fps_avg < 57.0)  // (busy near the whole frame while 60 fps is held is just a frame that fills its time)
        HINT("Frames are busy %.1f ms of a 16.7 ms budget %s and 60 fps is not held: the CPU side of rendering is the limit. Lower the resolution or turn off the upscaler or anti-aliasing (Settings > Video) and compare.", s->busy_avg, what);
    else if (s->ft_avg > 18.0 && s->busy_avg < 12.0)
        HINT("Frames take %.1f ms but the program works only %.1f ms of that: it is waiting (for the display, the GPU or another program), not computing. Check vsync and the display's refresh rate, a frame limiter, a capture or overlay tool, and power saving.", s->ft_avg, s->busy_avg);
    if (s->ft_p99 > s->ft_p50 * 2.5 && s->ft_p99 > 30.0 && s->spikes * 100 < s->frames * 3)
        HINT("Mostly steady with occasional long frames (99th percentile %.1f ms, longest %.0f ms; median %.1f ms): look for something else on the PC waking up, and compare the memory graph.", s->ft_p99, s->ft_max, s->ft_p50);
    if (run->mem_end_mb > run->mem_start_mb + 500)
        HINT("Memory grew by %u MB during the run (%u to %u MB). Steady growth that keeps going can slow a game down.", run->mem_end_mb - run->mem_start_mb, run->mem_start_mb, run->mem_end_mb);
    if (run->fg_generated && run->fg_real)
        HINT("Frame generation was on: %llu frames were generated between %llu real ones. The times above are of the real frames.", (unsigned long long)run->fg_generated, (unsigned long long)run->fg_real);
    if (!k) HINT("Nothing stands out: the frame times are steady (median %.1f ms, 99th percentile %.1f ms). If the game still looks wrong to you, say what you see when you report it.", s->ft_p50, s->ft_p99);
#undef HINT
    return k;
}
