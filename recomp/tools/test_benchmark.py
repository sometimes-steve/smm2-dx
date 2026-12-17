#!/usr/bin/env python3
"""Tests of the Debug page's frame-time numbers and benchmark (dx-23).

1. The statistics, the capture and the hints (runtime/perf.c) are built with the Build Helper's zig into a small program and fed synthetic frames.
2. With --game (the game set up, nothing else running that this driver did not start), the game is started hidden through the autoplay driver
   with LARECOMP_BENCH_START: a 20 s benchmark runs by itself, the report is saved when it ends, and the report is checked.

    python recomp/tools/test_benchmark.py            (run build-helper.cmd once first: it fetches zig; the game test needs the game set up and takes ~1 min)
    python recomp/tools/test_benchmark.py --game
"""
import re
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

RECOMP = Path(__file__).resolve().parents[1]
ZIG = RECOMP.parent / 'dist' / 'smm2-dx_data' / 'work' / 'zig' / 'zig.exe'

HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "perf.h"
static uint64_t g_now;
uint64_t plat_now_ns(void) { return g_now; }
uint64_t plat_memory_used(uint64_t *left) { *left = 0; return (uint64_t)(500 + (g_now / 1000000000ull)) << 20; }
uint64_t g_fg_real, g_fg_generated;
const char *game_level_name(void) { return "test level"; }
/* stdin: "<wanted seconds>", then one frame a line: "<period ms> <busy ms> <flags>"; stdout: the numbers of the whole run, the first 10 s and the rest */
static void show(const char *name, const PerfStats *s) {
    printf("%s frames=%u fps=%.2f low1=%.2f avg=%.2f p50=%.2f p95=%.2f p99=%.2f max=%.2f busy=%.2f o20=%u o33=%u o50=%u spikes=%u spc=%u comp=%u p30=%u\n", name,
           s->frames, s->fps_avg, s->fps_low1, s->ft_avg, s->ft_p50, s->ft_p95, s->ft_p99, s->ft_max, s->busy_avg, s->over20, s->over33, s->over50, s->spikes,
           s->spikes_compile, s->compile_frames, s->paced30);
}
int main(void) {
    double wanted;
    if (scanf("%lf", &wanted) != 1) return 2;
    perf_capture_start(wanted);
    double p, b;
    int fl;
    int first = 1;
    while (scanf("%lf %lf %d", &p, &b, &fl) == 3) {
        g_now += (uint64_t)(p * 1e6);
        if (fl & PERF_COMPILE) perf_compile_done();
        if (first) { first = 0; }
        perf_frame((uint64_t)(p * 1e6), (uint64_t)(b * 1e6), (fl & PERF_PACED30) != 0);
    }
    PerfRun run;
    printf("state=%d\n", perf_capture_state(NULL, NULL));
    if (!perf_capture_result(&run)) { printf("no result\n"); return 0; }
    PerfStats all, cold, warm;
    perf_stats_of(run.s, run.n, &all);
    show("all", &all);
    uint32_t k = 0;
    double t = 0;
    while (k < run.n && t < PERF_COLD_SECONDS * 1000.0) t += run.s[k++].period_ms;
    perf_stats_of(run.s, k, &cold);
    perf_stats_of(run.s + k, run.n - k, &warm);
    show("cold", &cold);
    show("warm", &warm);
    printf("mem start=%u end=%u peak=%u compiles=%u where=%s\n", run.mem_start_mb, run.mem_end_mb, run.mem_peak_mb, run.compiles, run.where);
    char hints[6][240];
    int nh = perf_hints(&run, &all, cold.frames ? &cold : NULL, warm.frames ? &warm : NULL, hints, 6);
    for (int i = 0; i < nh; i++) printf("hint: %s\n", hints[i]);
    PerfSample live[16];
    printf("recent=%u\n", perf_recent(live, 16));
    return 0;
}
'''


def frames(n, period=16.67, busy=8.0, flags=0):
    return [(period, busy, flags)] * n


def kv(text, name):
    line = next(l for l in text.splitlines() if l.startswith(name + ' '))
    return {k: float(v) for k, v in re.findall(r'(\w+)=([\d.]+)', line)}


class Perf(unittest.TestCase):
    exe = None

    @classmethod
    def setUpClass(cls):
        if not ZIG.exists():
            raise unittest.SkipTest(f'{ZIG} is missing: run build-helper.cmd once')
        cls.tmp = tempfile.TemporaryDirectory()
        t = Path(cls.tmp.name)
        (t / 'h.c').write_text(HARNESS)
        cls.exe = t / 'h.exe'
        r = subprocess.run([str(ZIG), 'cc', '-target', 'x86_64-windows-gnu', '-O1', '-Wall', f'-I{RECOMP / "runtime"}', str(t / 'h.c'),
                            str(RECOMP / 'runtime' / 'perf.c'), '-o', str(cls.exe)], capture_output=True, text=True)
        assert r.returncode == 0, r.stderr

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_frames(self, wanted, fr):
        text = f'{wanted}\n' + ''.join(f'{p} {b} {f}\n' for p, b, f in fr)
        r = subprocess.run([str(self.exe)], input=text.encode(), capture_output=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        return r.stdout.decode()

    def test_steady_60_fps(self):
        out = self.run_frames(5, frames(600))  # (10 s of frames, 5 s asked for: it stops after 5 s)
        self.assertIn('state=2', out)
        a = kv(out, 'all')
        self.assertAlmostEqual(a['fps'], 60.0, delta=0.2)
        self.assertAlmostEqual(a['p50'], 16.67, delta=0.01)
        self.assertEqual(a['spikes'], 0)
        self.assertEqual(a['o20'], 0)
        self.assertAlmostEqual(a['frames'], 300, delta=2)  # (5 s)
        self.assertIn('Nothing stands out', out)

    def test_percentiles_and_one_percent_low(self):
        fr = frames(98, 10.0) + [(100.0, 5.0, 0)] * 2 + frames(100, 10.0)  # (a capture of 1.85 s ends 67 frames after the two long ones)
        out = self.run_frames(1.85, fr)
        a = kv(out, 'all')
        self.assertEqual(a['frames'], 167)
        self.assertEqual(a['p50'], 10.0)
        self.assertEqual(a['p99'], 100.0)
        self.assertEqual(a['max'], 100.0)
        self.assertAlmostEqual(a['low1'], 10.0, delta=0.01)  # (the slowest 1% is two frames of 100 ms)
        self.assertEqual((a['o20'], a['o33'], a['o50']), (2, 2, 2))
        out = self.run_frames(60, fr)  # (still running: no result)
        self.assertIn('state=1', out)
        self.assertIn('no result', out)

    def test_hitches_in_compile_frames_are_hinted(self):
        fr = []
        for i in range(1500):  # 25 s: a 80 ms hitch with a compile every 100 frames
            fr.append((80.0, 70.0, 1) if i % 100 == 50 else (16.67, 8.0, 0))
        out = self.run_frames(24, fr)
        a = kv(out, 'all')
        self.assertGreaterEqual(a['spikes'], 10)
        self.assertEqual(a['spc'], a['spikes'])
        self.assertIn('shader finished compiling', out)

    def test_cold_start_is_apart(self):
        fr = []
        for i in range(2000):  # 10 s of rough frames, then smooth
            fr.append((60.0, 50.0, 1) if i < 120 and i % 2 == 0 else (16.67, 8.0, 0))
        out = self.run_frames(30, fr + frames(1800))
        cold, warm = kv(out, 'cold'), kv(out, 'warm')
        self.assertGreater(cold['p99'], 40)
        self.assertLess(warm['p99'], 20)
        self.assertEqual(warm['spikes'], 0)

    def test_waiting_not_working_is_hinted(self):
        out = self.run_frames(20, frames(1500, period=22.0, busy=3.0))
        self.assertIn('waiting', out)
        self.assertNotIn('Nothing stands out', out)

    def test_busy_frames_are_hinted(self):
        out = self.run_frames(20, frames(1500, period=19.0, busy=17.5))  # (60 fps is not held)
        self.assertIn('limit', out)

    def test_30fps_mode_is_noted_and_counted(self):
        out = self.run_frames(20, frames(1000, period=33.3, busy=30.0, flags=2))
        self.assertEqual(kv(out, 'all')['p30'], kv(out, 'all')['frames'])
        self.assertIn('30 fps mode', out)

    def test_memory_and_recent_history(self):
        out = self.run_frames(20, frames(1500))
        m = kv(out, 'mem')
        self.assertGreater(m['peak'], 0)
        self.assertIn('where=test level', out)
        self.assertIn('recent=16', out)


GAME = '--game' in sys.argv


@unittest.skipUnless(GAME, 'the game test needs --game')
class InGame(unittest.TestCase):
    def test_benchmark_runs_and_report_is_saved(self):
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import autoplay
        g = autoplay.Game()
        g.launch(hidden=True, to_course_world=True, extra_env={'LARECOMP_BENCH_START': '20'})
        try:
            g.wait(r'\[perf\] benchmark started', 120)
            line = g.wait(r'\[perf\] Performance report saved: (.*)', 120)
            path = Path(re.search(r'saved: (.*)', line).group(1).strip())
            text = path.read_text(errors='replace')
            self.assertIn('smm2-dx performance report', text)
            self.assertRegex(text, r'Benchmark: 20 s asked for')
            self.assertRegex(text, r'frame time \(ms')
            self.assertIn('== What it may mean', text)
            self.assertNotRegex(text, r'(?i)\b[a-z]:\\users\\')  # (no personal paths)
            self.assertNotIn('prod.keys', text.replace('Never included', ''))
            self.assertNotIn('token', text.lower().replace('tokens', ''))
        finally:
            g.stop()


if __name__ == '__main__':
    if GAME:
        sys.argv.remove('--game')
    unittest.main()
