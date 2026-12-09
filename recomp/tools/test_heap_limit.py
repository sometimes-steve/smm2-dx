#!/usr/bin/env python3
"""Test of the guest heap import on a device that allows less than the 3.2 GB heap (issue #65: a device reporting 2 GB for maxMemoryAllocationSize and
maxBufferSize, where the game died with a fail-fast at its first draw). LARECOMP_VK_GMEM_LIMIT_MB makes the game see such a device (runtime/nvn/vulkan/exec.c
gmem_direct_limit). Through the autoplay driver (no desktop input, no focus: see autoplay.py) it starts the game with a 1024 MB limit and checks that

  - the heap is imported at the limit, not whole ("guest heap imported ...: 1024 MB"), and the import is not tried again every draw;
  - the game gets to Course World without a crash report in the log, and keeps drawing (a picture of the window is more than a blank frame).

The game runs on a copy of the settings file.

    python recomp/tools/test_heap_limit.py        (needs the game set up; takes about a minute)
"""
import re
import shutil
import sys
import tempfile
import time
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import autoplay  # noqa: E402

LIMIT_MB = 1024


class HeapLimit(unittest.TestCase):
    def test_a_device_with_a_small_allocation_limit(self):
        g = autoplay.Game()
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp, ignore_errors=True)
        ini = tmp / 'smm2.ini'  # (so the test never writes the player's own settings)
        src = autoplay.DIST / 'smm2-dx_data' / 'smm2.ini'
        ini.write_text(src.read_text() if src.exists() else '')
        g.launch(to_course_world=True, extra_env={'LARECOMP_SETTINGS': str(ini), 'LARECOMP_VK_GMEM_LIMIT_MB': str(LIMIT_MB)})
        try:
            time.sleep(5)
            pic = g.shot('heap-limit')
            size = pic.stat().st_size
            time.sleep(5)
            alive = g.running()
            log = autoplay.LOG.read_text(errors='replace')
        finally:
            g.stop()
        imports = [int(m) for m in re.findall(r'\[vk\] guest heap imported for shader global memory: (\d+) MB', log)]
        self.assertTrue(imports, 'the heap was never imported')
        self.assertEqual(set(imports), {LIMIT_MB}, 'the heap import is not held to the limit: %s' % imports)
        self.assertLessEqual(len(imports), 2, 'the import is tried again and again: %s' % imports)
        self.assertNotRegex(log, r'FATAL|crash report|unhandled exception', 'the game crashed')
        self.assertTrue(alive, 'the game is not running any more')
        self.assertGreater(size, 100000, 'the window shows (almost) nothing: a %d byte picture' % size)


if __name__ == '__main__':
    unittest.main()
