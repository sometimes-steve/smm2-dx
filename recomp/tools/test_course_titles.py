#!/usr/bin/env python3
"""Tests of the translated course titles in OpenCourse World's course lists (runtime/services/nextr.h, dx-27 Auto Translate): builds the header
with the Build Helper's zig into a small program, feeds it a course list answer made here in the layout seen in a capture of Hot Courses, and
checks the titles, every structure's length and the message's size afterwards, and that titles go back to what they were when the answer
would not fit the packets it came in (and that an answer it does not know is left alone).

    python recomp/tools/test_course_titles.py        (run build-helper.cmd once first: it fetches zig)
"""
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path

RECOMP = Path(__file__).resolve().parents[1]
ZIG = RECOMP.parent / 'dist' / 'smm2-dx_data' / 'work' / 'zig' / 'zig.exe'

HARNESS = r'''
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "services/nextr.h"
/* usage: harness <min_total> <max_total>; the answer on stdin; stdout: the new answer, or nothing (exit 1) when it was left alone */
static bool tr(const char *in, char *out, size_t cap, void *user) {
    (void)user, (void)cap;
    if (!strcmp(in, "\xe5\x90\x88\xe4\xbd\x9c")) return strcpy(out, "Collaboration"), true;                         /* 合作 */
    if (!strcmp(in, "\xe5\xb9\xb3\xe5\x87\xa1")) return strcpy(out, "Ordinary"), true;                              /* 平凡 */
    if (!strcmp(in, "\xe3\x83\x9e\xe3\x83\xaa\xe3\x82\xaa\xe3\x81\xae\xe6\x83\x91\xe6\x98\x9f\xe6\x8e\xa2\xe6\x9f\xbb\xe8\xa8\x88\xe7\x94\xbb/P"))
        return strcpy(out, "Mario's Planet Survey Project/P and a rather long tail that has to be cut"), true;
    if (!strcmp(in, "\xe3\x81\x82\xe3\x81\xa4\xe3\x81\x84")) return strcpy(out, "Hot"), true;                                 /* あつい */
    if (!strcmp(in, "Same")) return strcpy(out, "Same"), true;  /* (a "translation" equal to the title: nothing to do) */
    return false;
}
int main(int argc, char **argv) {
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    static uint8_t in[1 << 18], out[1 << 18];
    size_t n = fread(in, 1, sizeof in, stdin);
    int changed = 0;
    size_t w = ntr_swap_in(in, n, out, sizeof out, (size_t)atol(argv[1]), (size_t)atol(argv[2]), tr, NULL, &changed);
    if (!w) return 1;
    fwrite(out, 1, w, stdout);
    return 0;
}
'''


def u16s(s):
    b = s.encode('utf-8') + b'\0'
    return struct.pack('<H', len(b)) + b


def course(i, title, desc):
    code = ('%09d' % i).replace('0', 'A').encode()
    body = struct.pack('<Q', 1000 + i) + struct.pack('<H', 10) + code + b'\0' + struct.pack('<Q', 77 + i)
    body += u16s(title) + (struct.pack('<H', 0) if desc == '' else u16s(desc)) + b'\x03\x06' + bytes(range(40))  # (the rest of the structure)
    return b'\0' + struct.pack('<I', len(body)) + body


def answer(titles, tail=b'\x05\0\0\0'):
    recs = b''.join(course(i + 1, t, 'あつい' if t == '平凡' else 'desc %d' % i) for i, t in enumerate(titles))
    rest = struct.pack('<BBIi', 0x73, 1, 22, 0x8054 - 0x10000) if False else bytes([0x73, 1]) + struct.pack('<II', 22, 0x8054)
    msg = rest + struct.pack('<I', len(titles)) + recs + tail
    return struct.pack('<I', len(msg)) + msg


def parse(msg):
    """(titles, descriptions); asserts the lengths are right: the size field, every structure's length, the end."""
    assert struct.unpack('<I', msg[:4])[0] == len(msg) - 4, 'message size'
    count = struct.unpack('<I', msg[14:18])[0]
    pos, titles, descs = 18, [], []
    for _ in range(count):
        assert msg[pos] == 0
        ln = struct.unpack('<I', msg[pos + 1:pos + 5])[0]
        c = msg[pos + 5:pos + 5 + ln]
        assert len(c) == ln, 'structure runs past the message'
        o = 8 + 12 + 8
        tl = struct.unpack('<H', c[o:o + 2])[0]
        assert c[o + 2 + tl - 1] == 0
        titles.append(c[o + 2:o + 2 + tl - 1].decode('utf-8'))
        o += 2 + tl
        dl = struct.unpack('<H', c[o:o + 2])[0]
        assert c[o + 2 + dl - 1] == 0
        descs.append(c[o + 2:o + 2 + dl - 1].decode('utf-8'))
        assert c[o + 2 + dl:o + 2 + dl + 2] == b'\x03\x06', 'what follows the description moved'
        pos += 5 + ln
    return titles, descs, msg[pos:]


class CourseTitles(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not ZIG.exists():
            raise unittest.SkipTest('zig is not there: run build-helper.cmd once')
        cls.dir = tempfile.TemporaryDirectory()
        src = Path(cls.dir.name) / 'h.c'
        src.write_text(HARNESS, encoding='utf-8')
        cls.exe = Path(cls.dir.name) / 'h.exe'
        r = subprocess.run([str(ZIG), 'cc', '-target', 'x86_64-windows-gnu', '-O1', '-Wall', '-I', str(RECOMP / 'runtime'), str(src), '-o', str(cls.exe)],
                           capture_output=True, text=True)
        assert r.returncode == 0, r.stderr

    @classmethod
    def tearDownClass(cls):
        cls.dir.cleanup()

    def run_h(self, msg, lo, hi):
        r = subprocess.run([str(self.exe), str(lo), str(hi)], input=msg, capture_output=True)
        return r.stdout if r.returncode == 0 else None

    def test_titles_translated_and_marked(self):
        titles = ['Snow Land WOW', '合作', 'マリオの惑星探査計画/P', 'Same', '日本語']
        msg = answer(titles)
        out = self.run_h(msg, 1, 10 ** 6)
        self.assertIsNotNone(out)
        t, d, tail = parse(out)
        self.assertEqual(t[0], 'Snow Land WOW')                       # (not a translated one: as it was)
        self.assertEqual(t[1], '[文A] Collaboration')
        self.assertTrue(t[2].startswith('[文A] Mario') and len(t[2]) == 32, t[2])  # (cut at 32 characters)
        self.assertEqual(t[3], 'Same')
        self.assertEqual(t[4], '日本語')                                # (no translation: as it was)
        self.assertEqual(d, ['desc %d' % i for i in range(5)])
        t, d, _ = parse(self.run_h(answer(['平凡']), 1, 10 ** 6))
        self.assertEqual((t, d), (['[文A] Ordinary'], ['[Auto-translated] Hot']))
        self.assertEqual(tail, b'\x05\0\0\0')

    def test_empty_description_is_a_length_of_zero(self):  # (as the server sends it: one such course must not stop the others)
        recs = course(1, '合作', '') + course(2, '平凡', 'desc')
        msg = bytes([0x73, 1]) + struct.pack('<II', 22, 0x8054) + struct.pack('<I', 2) + recs
        msg = struct.pack('<I', len(msg)) + msg
        t, d, _ = parse(self.run_h(msg, 1, 10 ** 6))
        self.assertEqual((t, d), (['[文A] Collaboration', '[文A] Ordinary'], ['', 'desc']))

    def test_nothing_to_translate_is_left_alone(self):
        self.assertIsNone(self.run_h(answer(['Snow Land WOW', 'Same']), 1, 10 ** 6))

    def test_titles_go_back_until_it_fits(self):
        titles = ['合作', 'マリオの惑星探査計画/P', '平凡']
        msg = answer(titles)
        full = self.run_h(msg, 1, 10 ** 6)
        grown = len(full) - len(msg)
        out = self.run_h(msg, 1, len(msg) + 5)  # (room for only a little more than it was)
        self.assertIsNotNone(out)
        self.assertLessEqual(len(out), len(msg) + 5)
        t, _, _ = parse(out)
        self.assertLess(sum(x.startswith('[文A] ') for x in t), 3)
        # a size the answer cannot reach even with every title back to what it was
        self.assertIsNone(self.run_h(msg, len(msg) + grown + 100, len(msg) + grown + 200))

    def test_unknown_answers_are_left_alone(self):
        msg = bytearray(answer(['合作']))
        bad = bytes(msg[:4]) + bytes([0x74]) + bytes(msg[5:])         # (another protocol)
        self.assertIsNone(self.run_h(bad, 1, 10 ** 6))
        short = bytes(msg[:-6])                                       # (cut: the size does not match)
        self.assertIsNone(self.run_h(short, 1, 10 ** 6))


if __name__ == '__main__':
    unittest.main()
