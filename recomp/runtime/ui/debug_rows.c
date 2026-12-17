// The Debug page's pictures and numbers (runtime/ui/menu.c tab_debug) and the small on-screen graph (dx-23): a frame-time graph, the frame
// rate and the memory over the last five minutes, the statistics of the last benchmark (or of the last minute of play), and a box
// while a benchmark runs. The data is runtime/perf.c's. Plain C.
#include "ui/debug_rows.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../perf.h"
#include "cards.h"
#include "option_rows.h"

#define COL_OK menu_accent(210)
#define COL_SLOW IM_COL32(240, 180, 60, 235)
#define COL_BAD IM_COL32(235, 80, 70, 245)
#define COL_COMPILE IM_COL32(90, 190, 255, 255)

static void label(ImDrawList *dl, ImVec2 p, const char *t, ImU32 col) { ImDrawList_AddText_Vec2(dl, p, col, t, NULL); }

// the graph's frame: a dark panel, and the lines at the given values (y of v: ymax at the top, 0 at the bottom)
static void panel(ImDrawList *dl, ImVec2 o, float w, float h) {
    ImDrawList_AddRectFilled(dl, o, IM_VEC2(o.x + w, o.y + h), IM_COL32(0, 0, 0, 90), 4, 0);
    ImDrawList_AddRect(dl, o, IM_VEC2(o.x + w, o.y + h), menu_accent(60), 4, 0, 1.0f);
}
static double s_ymin;  // the value at the graph's bottom (0 unless set: the memory graph shows its own range)
static float yat(ImVec2 o, float h, double v, double ymax) {
    if (v > ymax) v = ymax;
    if (v < s_ymin) v = s_ymin;
    return o.y + h - (float)((v - s_ymin) / (ymax - s_ymin)) * h;
}
static void guide(ImDrawList *dl, ImVec2 o, float w, float h, double v, double ymax, const char *text) {
    float y = yat(o, h, v, ymax);
    ImDrawList_AddLine(dl, IM_VEC2(o.x, y), IM_VEC2(o.x + w, y), IM_COL32(255, 255, 255, 40), 1.0f);
    ImVec2 ts;
    igCalcTextSize(&ts, text, NULL, false, -1.0f);
    ImVec2 lp = IM_VEC2(o.x + 4, y - ts.y - 1);
    ImDrawList_AddRectFilled(dl, IM_VEC2(lp.x - 2, lp.y), IM_VEC2(lp.x + ts.x + 2, lp.y + ts.y), IM_COL32(0, 0, 0, 150), 2, 0);  // (readable over the bars)
    label(dl, lp, text, IM_COL32(235, 232, 220, 255));
}

// bars, one per frame: the colour tells how long it was; a blue tick on top where a shader finished compiling
static void frame_bars(ImDrawList *dl, ImVec2 o, float w, float h, const PerfSample *s, uint32_t n, uint32_t slots, double ymax) {
    if (!n) return;
    float bw = w / slots;
    ImDrawList_PushClipRect(dl, o, IM_VEC2(o.x + w, o.y + h), true);
    for (uint32_t i = 0; i < n; i++) {
        float x1 = o.x + w - (n - i - 1) * bw, x0 = x1 - bw;
        double v = s[i].period_ms;
        ImU32 col = v > 33.4 ? COL_BAD : v > 20.0 ? COL_SLOW : COL_OK;
        ImDrawList_AddRectFilled(dl, IM_VEC2(x0 + (bw > 3 ? 0.5f : 0), yat(o, h, v, ymax)), IM_VEC2(x1 - (bw > 3 ? 0.5f : 0), o.y + h), col, 0, 0);
        if (s[i].flags & PERF_COMPILE) ImDrawList_AddRectFilled(dl, IM_VEC2(x0, o.y), IM_VEC2(x1, o.y + 3), COL_COMPILE, 0, 0);
    }
    ImDrawList_PopClipRect(dl);
}

// a line over the last seconds, filled under, with the highest and the latest value written at the right
static void history_line(ImDrawList *dl, ImVec2 o, float w, float h, const double *v, uint32_t n, uint32_t slots, double ymax, ImU32 col) {
    if (n < 2) return;
    float dx = w / (slots - 1);
    ImVec2 pts[300 + 2];
    uint32_t m = n > 300 ? 300 : n;
    for (uint32_t i = 0; i < m; i++) pts[i] = IM_VEC2(o.x + w - (m - 1 - i) * dx, yat(o, h, v[n - m + i], ymax));
    // (a convex fill is only right for a convex shape: the area under the line is split into thin trapezoids)
    for (uint32_t i = 0; i + 1 < m; i++) {
        ImVec2 q[4] = {pts[i], pts[i + 1], IM_VEC2(pts[i + 1].x, o.y + h), IM_VEC2(pts[i].x, o.y + h)};
        ImDrawList_AddConvexPolyFilled(dl, q, 4, (col & 0x00FFFFFFu) | 0x30000000u);
    }
    ImDrawList_AddPolyline(dl, pts, (int)m, col, 0, 2.0f);
}

static void title_line(ImDrawList *dl, ImVec2 o, float w, const char *left, const char *right) {
    float fs = igGetFontSize();
    label(dl, IM_VEC2(o.x, o.y), left, menu_muted());
    label(dl, IM_VEC2(o.x + w - text_w(right), o.y), right, IM_COL32(240, 236, 224, 255));
    (void)fs;
}

void debug_graphs(void) {
    float fs = igGetFontSize();
    ImDrawList *dl = igGetWindowDrawList();
    enum { SLOTS = 240, MAXS = 300 };
    static PerfSample fr[SLOTS];
    static PerfSecond sc[MAXS];
    uint32_t nf = perf_recent(fr, SLOTS), ns = perf_seconds(sc, MAXS);
    double fps[MAXS], mem[MAXS];
    double fmax = 0, mmax = 0, mmin = 1e12;
    for (uint32_t i = 0; i < ns; i++) {
        fps[i] = sc[i].fps, mem[i] = sc[i].mem_mb;
        if (i + 60 >= ns && fps[i] > fmax) fmax = fps[i];  // (the last minute: a loading second of 1000 fps long ago does not flatten the graph)
        if (mem[i] > mmax) mmax = mem[i];
        if (mem[i] < mmin) mmin = mem[i];
    }
    PerfStats st;
    perf_stats_of(fr, nf, &st);
    char l[96], r[96];
    ImVec2 o;
    float gh = fs * 6.0f, w;

    opt_section("Frame Time");
    w = opt_block(gh + fs * 1.8f, &o);
    snprintf(r, sizeof r, nf ? "%.1f ms   99th %.1f ms   longest %.0f ms" : "no frames yet", st.ft_avg, st.ft_p99, st.ft_max);
    title_line(dl, o, w, "Last 4 seconds", r);
    o.y += fs * 1.5f;
    panel(dl, o, w, gh);
    double ymax = 50.0;
    frame_bars(dl, o, w, gh, fr, nf, SLOTS, ymax);
    guide(dl, o, w, gh, 33.3, ymax, "33 ms (30 fps)");  // (over the bars: the labels stay readable)
    guide(dl, o, w, gh, 16.7, ymax, "16.7 ms (60 fps)");

    opt_section("Frame Rate");
    w = opt_block(gh + fs * 1.8f, &o);
    if (ns) snprintf(r, sizeof r, "%.0f fps now   %.0f at most last minute", fps[ns - 1], fmax);
    else snprintf(r, sizeof r, "no frames yet");
    title_line(dl, o, w, "Last 5 minutes", r);
    o.y += fs * 1.5f;
    panel(dl, o, w, gh);
    double fy = fmax <= 70 ? 70 : ceil((fmax > 300 ? 300 : fmax) / 30) * 30;
    guide(dl, o, w, gh, 60, fy, "60");
    guide(dl, o, w, gh, 30, fy, "30");
    history_line(dl, o, w, gh, fps, ns, MAXS, fy, COL_OK);

    opt_section("Memory");
    w = opt_block(gh + fs * 1.8f, &o);
    if (ns) snprintf(r, sizeof r, "%.0f MB now   %.0f MB at most", mem[ns - 1], mmax);
    else snprintf(r, sizeof r, "no samples yet");
    title_line(dl, o, w, "Last 5 minutes", r);
    o.y += fs * 1.5f;
    panel(dl, o, w, gh);
    // (not from zero: a climb of a few hundred MB would not show against 11 GB. The range and its ends are written on the graph)
    double my = ceil((mmax + 64) / 256) * 256, mn = floor((mmin < mmax ? mmin : mmax) * 0.98 / 256) * 256;
    if (ns == 0) my = 256, mn = 0;
    if (my - mn < 512) mn = my - 512 < 0 ? 0 : my - 512;
    s_ymin = mn;
    history_line(dl, o, w, gh, mem, ns, MAXS, my, IM_COL32(150, 130, 240, 255));
    snprintf(l, sizeof l, "%.0f MB", my);
    label(dl, IM_VEC2(o.x + 4, o.y + 2), l, menu_muted());
    snprintf(l, sizeof l, "%.0f MB", mn);
    label(dl, IM_VEC2(o.x + 4, o.y + gh - fs - 2), l, menu_muted());
    s_ymin = 0;
}

static void num_row(const char *name, const char *value, const char *desc) { opt_action(name, value, desc, true); }

void debug_stats_rows(void) {
    PerfRun run;
    static PerfSample live[PERF_LIVE_MAX];
    bool have = perf_capture_result(&run);
    if (!have) perf_live_run(&run, live);
    PerfStats s;
    perf_stats_of(run.s, run.n, &s);
    char v[96];
    opt_section(have ? "Last Benchmark" : "Last Minute of Play");
    if (!s.frames) {
        num_row("Frames", "none yet", "Nothing has been recorded yet: play, or run a benchmark.");
        return;
    }
    snprintf(v, sizeof v, "%u in %.1f s", s.frames, s.seconds);
    num_row("Frames", v, "The frames the numbers below are of: presented game frames and the time they took. Frames that frame generation adds in between are left out.");
    snprintf(v, sizeof v, "%.1f fps", s.fps_avg);
    num_row("Average Frame Rate", v, "Frames divided by the time they took.");
    snprintf(v, sizeof v, "%.1f fps", s.fps_low1);
    num_row("1% Low", v, "The frame rate of the slowest one frame in a hundred: how bad the worst moments felt.");
    snprintf(v, sizeof v, "%.1f ms", s.ft_avg);
    num_row("Frame Time, Average", v, "Time between two presented frames. 16.7 ms is 60 frames a second.");
    snprintf(v, sizeof v, "%.1f ms", s.ft_p50);
    num_row("Frame Time, Median", v, "Half of the frames were quicker than this.");
    snprintf(v, sizeof v, "%.1f ms", s.ft_p95);
    num_row("Frame Time, 95th Percentile", v, "19 frames in 20 were quicker than this.");
    snprintf(v, sizeof v, "%.1f ms", s.ft_p99);
    num_row("Frame Time, 99th Percentile", v, "99 frames in 100 were quicker than this. A value far above the median means stutter.");
    snprintf(v, sizeof v, "%.0f ms", s.ft_max);
    num_row("Longest Frame", v, "The one longest frame.");
    snprintf(v, sizeof v, "%.1f ms of %.1f", s.busy_avg, s.ft_avg);
    num_row("Busy Time", v, "How much of each frame the presenting thread was working rather than waiting. Close to the frame time: the program is the limit. Far below it: it is waiting for something else (the display, the GPU, another program). This is not GPU time.");
    snprintf(v, sizeof v, "%u over 20 ms, %u over 33, %u over 50", s.over20, s.over33, s.over50);
    num_row("Slow Frames", v, "How many frames took longer than 20, 33.4 and 50 ms.");
    snprintf(v, sizeof v, "%u (%u with a shader compile)", s.spikes, s.spikes_compile);
    num_row("Hitches", v, "Frames that took over 1.5 times the median. In how many of them a shader or pipeline finished compiling: new shaders are the usual cause of stutter at first.");
    if (s.paced30) {
        snprintf(v, sizeof v, "%u frames", s.paced30);
        num_row("In the Game's 30 FPS Mode", v, "Frames in which the game was in its own 30 fps mode, which it takes when frames do not fit in 60 fps.");
    }
    snprintf(v, sizeof v, "%u MB (up to %u)", run.mem_end_mb, run.mem_peak_mb);
    num_row("Memory", v, "This program's memory now, and the most it used during the run.");
}

void debug_hint_rows(void) {
    PerfRun run;
    static PerfSample live[PERF_LIVE_MAX];
    if (!perf_capture_result(&run)) perf_live_run(&run, live);
    PerfStats all, cold = {0}, warm = {0};
    perf_stats_of(run.s, run.n, &all);
    if (run.captured && all.seconds > PERF_COLD_SECONDS * 2) {  // the first seconds apart from the rest
        uint32_t k = 0;
        double t = 0;
        while (k < run.n && t < PERF_COLD_SECONDS * 1000.0) t += run.s[k++].period_ms;
        perf_stats_of(run.s, k, &cold);
        perf_stats_of(run.s + k, run.n - k, &warm);
    }
    static char hints[6][240];
    int nh = perf_hints(&run, &all, cold.frames ? &cold : NULL, warm.frames ? &warm : NULL, hints, 6);
    opt_section("What It May Mean");
    float fs = igGetFontSize();
    ImDrawList *dl = igGetWindowDrawList();
    for (int i = 0; i < nh; i++) {
        ImVec2 o, sz;
        float w = opt_block(-1, &o);
        igCalcTextSize(&sz, hints[i], NULL, false, w);
        opt_block(sz.y + fs * 0.4f, &o);
        ImDrawList_AddText_FontPtr(dl, igGetFont(), fs, o, IM_COL32(240, 236, 224, 255), hints[i], NULL, w, NULL);
    }
    float w2;
    ImVec2 o2, sz2;
    static const char *const note = "These are hints from the numbers, not measurements of a cause. Busy time is not GPU time, and frames added by frame generation are not counted.";
    w2 = opt_block(-1, &o2);
    igCalcTextSize(&sz2, note, NULL, false, w2);
    opt_block(sz2.y + fs * 0.4f, &o2);
    ImDrawList_AddText_FontPtr(dl, igGetFont(), fs, o2, menu_muted(), note, NULL, w2, NULL);
}

// ---- on screen
void debug_overlay(ImVec2 display, float scale, float *top_y) {
    static PerfSample fr[120];
    static PerfSecond sc[2];
    uint32_t nf = perf_recent(fr, 120), ns = perf_seconds(sc, 2);
    float fs = igGetFontSize(), w = fs * 13, h = fs * 3, pad = fs * 0.4f;
    (void)scale;
    float x = display.x - 16 * scale - w - pad * 2, y = *top_y;
    ImDrawList *dl = igGetForegroundDrawList_Nil();
    ImDrawList_AddRectFilled(dl, IM_VEC2(x, y), IM_VEC2(x + w + pad * 2, y + h + fs * 1.3f + pad * 2), IM_COL32(0, 0, 0, 130), 4, 0);
    PerfStats st;
    perf_stats_of(fr, nf, &st);
    char t[96];
    snprintf(t, sizeof t, "%.0f fps  %.1f ms  %u MB", st.fps_avg, st.ft_avg, ns ? sc[ns - 1].mem_mb : 0);
    ImDrawList_AddText_Vec2(dl, IM_VEC2(x + pad, y + pad), IM_COL32(255, 255, 255, 235), t, NULL);
    ImVec2 o = IM_VEC2(x + pad, y + pad + fs * 1.3f);
    frame_bars(dl, o, w, h, fr, nf, 120, 50.0);
    float y16 = yat(o, h, 16.7, 50.0);
    ImDrawList_AddLine(dl, IM_VEC2(o.x, y16), IM_VEC2(o.x + w, y16), IM_COL32(255, 255, 255, 60), 1.0f);
    *top_y = y + h + fs * 1.3f + pad * 2 + 6 * scale;
}

void debug_capture_box(ImVec2 display, float scale) {
    double el, total;
    if (perf_capture_state(&el, &total) != PERF_RUNNING) return;
    float fs = igGetFontSize();
    char t[120];
    snprintf(t, sizeof t, "Benchmark: %.0f s left. Play normally.", total - el > 0 ? total - el : 0);
    float w = text_w(t) + 24 * scale, h = fs * 1.2f + 12 * scale;
    ImDrawList *dl = igGetForegroundDrawList_Nil();
    ImVec2 p = IM_VEC2((display.x - w) * 0.5f, 16 * scale);
    ImDrawList_AddRectFilled(dl, p, IM_VEC2(p.x + w, p.y + h), IM_COL32(0, 0, 0, 170), 6, 0);
    ImDrawList_AddRectFilled(dl, p, IM_VEC2(p.x + w * (float)(el / total), p.y + 3 * scale), menu_accent(255), 0, 0);
    ImDrawList_AddText_Vec2(dl, IM_VEC2(p.x + 12 * scale, p.y + 6 * scale), IM_COL32(255, 255, 255, 240), t, NULL);
}
