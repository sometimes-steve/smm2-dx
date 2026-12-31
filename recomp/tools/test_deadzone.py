#!/usr/bin/env python3
"""Test of the stick dead zone (dx-17) in the running game, through the autoplay driver (no desktop input, no focus: see autoplay.py).
It starts the game hidden with a scripted left stick held part of the way left and reads in the log whether the game was told the stick points left:
with no dead zone it is; with a 40% dead zone the same stick is not; a stick at full tilt still is. The game runs on a copy of the settings file.

    python recomp/tools/test_deadzone.py        (needs the game set up; takes about two minutes)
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

STICK_LEFT = 1 << 16  # the button bit the game is given for a left stick past about half way


class DeadZone(unittest.TestCase):
    def left_seen(self, percent, x):
        """Was "stick left" among the buttons the game read, with the left dead zone at percent and the stick held at x (of -32767)?"""
        g = autoplay.Game()
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp, ignore_errors=True)
        ini = tmp / 'smm2.ini'  # (so the test never writes the player's own settings)
        src = autoplay.DIST / 'smm2-dx_data' / 'smm2.ini'
        lines = [ln for ln in (src.read_text().splitlines() if src.exists() else []) if not ln.startswith(('deadzone_', 'skip_mode_select'))]
        ini.write_text('\n'.join(lines + [f'deadzone_left = {percent}', 'skip_mode_select = 0']) + '\n')
        g.launch(hidden=True, extra_env={'LARECOMP_SETTINGS': str(ini), 'LARECOMP_INPUT': '1',
                                         'LARECOMP_HOST_INPUT': f'0:lstick:{x}/0:100000000'})
        try:
            g.wait(r'\[input\] GetNpadState', 180)
            time.sleep(5)
            log = autoplay.LOG.read_text(errors='replace')
        finally:
            g.stop()
        return any(int(b, 16) & STICK_LEFT for b in re.findall(r'\[input\] id (?:0|0x0) buttons (0x[0-9a-f]+)', log))

    def test_no_dead_zone_passes_the_stick_on(self):
        self.assertTrue(self.left_seen(0, -20000))

    def test_dead_zone_holds_the_stick_at_rest(self):
        self.assertFalse(self.left_seen(40, -20000))

    def test_full_tilt_still_reaches_the_game(self):
        self.assertTrue(self.left_seen(40, -32767))


if __name__ == '__main__':
    unittest.main()
