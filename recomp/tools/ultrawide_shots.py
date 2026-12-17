#!/usr/bin/env python3
"""Pictures of the experimental Ultrawide setting, through the autoplay driver (no desktop input, no focus: see autoplay.py).
It starts the game hidden on a copy of the settings with Ultrawide on and a forced window shape (LARECOMP_WIDE_TEST: the shape relative to 16:9,
so 1.31 is 21:9 and 2.0 is 32:9), gets into an Endless Challenge course (Easy, the run the player left: it is not played, so nothing is lost), and
saves a picture of the course and of the Course World menu.

    python recomp/tools/ultrawide_shots.py [shape ...]       (default 1.31 2.0; the pictures are in dist/smm2-dx_log/autoplay/shots/uw-<shape>-*.png)
"""
import shutil
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import autoplay  # noqa: E402


def main(shapes):
    g = autoplay.Game()
    tmp = Path(tempfile.mkdtemp())
    try:
        ini = tmp / 'smm2.ini'  # (so the player's own settings are never written)
        src = autoplay.DIST / 'smm2-dx_data' / 'smm2.ini'
        ini.write_text((src.read_text() if src.exists() else '') + '\nultrawide = 1\n')
        for shape in shapes:
            g.launch(hidden=True, to_course_world=True, extra_env={'LARECOMP_SETTINGS': str(ini), 'LARECOMP_WIDE_TEST': shape})
            try:
                print(g.shot(f'uw-{shape}-menu'))
                try:
                    g.wait(r'\[mod\] course playing: [1-9]', 25)
                except SystemExit:
                    g.enter_endless()
                time.sleep(8)
                print(g.shot(f'uw-{shape}-course'))
                g.do('wait:3')
                print(g.shot(f'uw-{shape}-course2'))
            finally:
                g.stop()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == '__main__':
    main(sys.argv[1:] or ['1.31', '2.0'])
