#!/usr/bin/env python3
"""Test of the menu's row IDs (issue #62: the Controls page showed Dear ImGui's red "2 visible items with conflicting ID" box, because the controller's
and the keyboard's binding rows share their labels: A, B, X...). It runs the game through the autoplay driver (no desktop input, no focus: see
autoplay.py) with LARECOMP_ID_TEST=1 (runtime/ui/option_rows.c), opens the menu on the Controls page and lets the game check itself:

  - ids: every row's ImGui ID is noted as it is drawn and a repeat is logged as "[ui] id conflict" (on screen or not);
  - hover: the pointer is moved over one visible row after another, and ImGui's own check (several items under the pointer with one ID) is logged too.

The test fails on any "[ui] id conflict" line, and when the page was never checked (no "[ui] id test: N rows" line). The game runs on a copy of the
settings file.

    python recomp/tools/test_controls_ids.py        (needs the game set up; takes about a minute)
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

CONTROLS_TAB = 8  # (menu.c k_page_names)
MIN_ROWS = 40 # the Controls page: the settings rows, 16 controller bindings, 24 keyboard bindings, the resets, the shortcuts


class ControlsIds(unittest.TestCase):
    def test_no_two_rows_share_an_id(self):
        g = autoplay.Game()
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp, ignore_errors=True)
        ini = tmp / 'smm2.ini'  # (so the test never writes the player's own settings)
        src = autoplay.DIST / 'smm2-dx_data' / 'smm2.ini'
        ini.write_text(src.read_text() if src.exists() else '')
        # the menu opens at presented frame 4000 (LARECOMP_MENU_AT, nvn/vulkan/device.c: the count jumps from about 500 to 3000 while the game
        # starts, so a frame in that gap is never presented) on its Controls page (LARECOMP_MENU_TAB, ui/menu.c)
        g.launch(extra_env={'LARECOMP_SETTINGS': str(ini), 'LARECOMP_ID_TEST': '1', 'LARECOMP_MENU_TAB': str(CONTROLS_TAB),
                            'LARECOMP_MENU_AT': '4000'})
        try:
            g.wait(r'\[ui\] id test: \d+ rows', 150)
            time.sleep(10)  # (the pointer visits the rows: 3 frames each)
            log = autoplay.LOG.read_text(errors='replace')
        finally:
            g.stop()
        counts = [int(n) for n in re.findall(r'\[ui\] id test: (\d+) rows', log)]
        self.assertTrue(counts, 'the menu never reported its rows: did it open?')
        self.assertGreaterEqual(max(counts), MIN_ROWS, 'the Controls page was not the one checked (rows seen: %s)' % counts)
        conflicts = re.findall(r'^.*\[ui\] id conflict.*$', log, re.M)
        self.assertEqual(conflicts, [], 'rows share an ImGui ID')


if __name__ == '__main__':
    unittest.main()
