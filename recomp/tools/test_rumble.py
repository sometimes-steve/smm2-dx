#!/usr/bin/env python3
"""Test of controller rumble (dx-19) in the running game, through the autoplay driver (no desktop input, no focus: see autoplay.py). It starts the
game hidden, sends it vibration requests through the test control file (player 4, which the game itself leaves alone) and reads in the log what the
motors were to do. A test run never drives a real controller (runtime/hle/rumble.c), so nothing buzzes. The game runs on a copy of the settings file.

It does not show that the game's own requests arrive, or that a controller vibrates: those are checked by playing.

    python recomp/tools/test_rumble.py        (needs the game set up; takes a minute or two)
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


class Rumble(unittest.TestCase):
    def request(self, *settings):
        """The log's rumble lines for one request (low 0.5, high 0.25) that is never renewed, with these settings lines."""
        g = autoplay.Game()
        tmp = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, tmp, ignore_errors=True)
        ini = tmp / 'smm2.ini'  # (so the test never writes the player's own settings)
        src = autoplay.DIST / 'smm2-dx_data' / 'smm2.ini'
        lines = [ln for ln in (src.read_text().splitlines() if src.exists() else []) if not ln.startswith(('rumble', 'skip_mode_select'))]
        ini.write_text('\n'.join(lines + ['skip_mode_select = 0', *settings]) + '\n')
        g.launch(hidden=True, extra_env={'LARECOMP_SETTINGS': str(ini)})
        try:
            time.sleep(5)
            g.send('rumble 0.5 0.25')
            time.sleep(3)
            log = autoplay.LOG.read_text(errors='replace')
        finally:
            g.stop()
        return re.findall(r'\[rumble\] player 4: (.*)', log)

    def test_a_request_starts_and_ends(self):
        self.assertEqual(self.request('rumble = 1', 'rumble_strength = 100'), ['on, low 32767 high 16383', 'off'])

    def test_strength_scales_it(self):
        self.assertEqual(self.request('rumble = 1', 'rumble_strength = 50'), ['on, low 16383 high 8191', 'off'])

    def test_off_is_silent(self):
        self.assertEqual(self.request('rumble = 0'), [])


if __name__ == '__main__':
    unittest.main()
