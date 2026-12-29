#!/usr/bin/env python3
"""Tests of the Search tab's course list (games/smm2/mods/search.c): builds it with the Build Helper's zig into a small program that
feeds it made-up courses, and checks what each word filter finds and that the list comes back from its file as it went in.

    python recomp/tools/test_course_search.py        (run build-helper.cmd once first: it fetches zig)
"""
import subprocess
import tempfile
import unittest
from pathlib import Path

RECOMP = Path(__file__).resolve().parents[1]
ZIG = RECOMP.parent / 'dist' / 'smm2-dx_data' / 'work' / 'zig' / 'zig.exe'

HARNESS = r'''
#include "games/smm2/mods/search.c"

// the rest of the program search.c is linked with, none of which these tests reach
Settings g_settings;
uint64_t g_test_buttons, g_test_buttons_until;
_Atomic int g_present_hidden;
volatile int g_audio_muted;
int http_request(const char *m, const char *u, const char *h, const void *b, size_t n, int ms, HttpResponse *r) { abort(); }
void http_free(HttpResponse *r) {}
int username_clean(uint8_t *s, size_t len) { return 0; }
unsigned char *stbi_load_from_memory(const unsigned char *b, int n, int *w, int *h, int *c, int want) { return NULL; }
void stbi_image_free(void *p) {}
void rt_log(const char *fmt, ...) {}
uint64_t renderer_present_count(void) { return 0; }
void touch_test(int32_t x, int32_t y, bool down) {}

// search.c's cache file needs to know the service: a made-up one
bool ocw_rest_target(char *domain, size_t cap, char maker[12]) {
    snprintf(domain, cap, "example.test");
    maker[0] = 0;
    return true;
}

static const char *JSON =
    "[{\"id\":\"HHH-BBB-CCC\",\"title\":\"Bowser's Castle Run\",\"description\":\"Two players welcome\",\"owner_id\":\"MMMNNNPPP\","
    "  \"owner\":{\"username\":\"Luigi\"},\"likes\":7,\"plays\":20,\"created\":\"2025-12-19T22:19:44.582777Z\"},"
    " {\"id\":\"DDD-FFF-GGG\",\"title\":\"\\u30de\\u30ea\\u30aa\",\"description\":\"\",\"owner_id\":\"QQQRRRSSS\",\"owner\":{\"username\":\"Peach\"}}]";

static void show(const char *name, const char *title, const char *desc, const char *maker) {
    SearchFilter f;
    memset(&f, 0, sizeof f);
    f.style = f.theme = f.tag = -1;
    snprintf(f.title, sizeof f.title, "%s", title);
    snprintf(f.description, sizeof f.description, "%s", desc);
    snprintf(f.maker, sizeof f.maker, "%s", maker);
    printf("%s=", name);
    for (size_t i = 0; i < S.n; i++)
        if (match(&S.a[i], &f)) printf("%.3s;", S.a[i].id);
    printf("\n");
}

static void all(const char *when) {
    printf("[%s]\n", when);
    show("none", "", "", "");
    show("title", "castle", "", "");
    show("title_caps", "BOWSER'S", "", "");
    show("title_japanese", "\xe3\x83\xaa", "", "");
    show("title_absent", "castles", "", "");
    show("desc", "", "two PLAYERS", "");
    show("desc_is_not_title", "players", "", "");
    show("maker_name", "", "", "lui");
    show("maker_id", "", "", "qqqrrr");
    show("both", "castle", "", "peach");
    const Entry *e = &S.a[0];
    printf("kept=%u,%u,%lld,%s\n", e->likes, e->plays, (long long)e->created, text_field(e, TEXT_DESCRIPTION));
}

int main(void) {
    Json *j = json_parse(JSON, strlen(JSON));
    for (size_t i = 0; i < json_len(j); i++) {
        Entry e;
        if (parse_entry(json_at(j, i), &e)) merge_entry(&e);
    }
    all("read");
    S.saved = 1;
    cache_save();
    S.n = 0, S.cap = 0, S.a = NULL, S.ht = NULL, S.ht_cap = 0;
    cache_load();
    all("from the file");
    // a course read again takes the old one's place, words and all
    Json *again = json_parse("{\"id\":\"HHH-BBB-CCC\",\"title\":\"Renamed\"}", strlen("{\"id\":\"HHH-BBB-CCC\",\"title\":\"Renamed\"}"));
    Entry e;
    if (parse_entry(again, &e)) merge_entry(&e);
    printf("again=%zu,%s\n", S.n, text_field(&S.a[0], TEXT_TITLE));
    // the results list: newest first, a page at a time
    SearchFilter any;
    memset(&any, 0, sizeof any);
    any.style = any.theme = any.tag = -1;
    S.a[0].created = 100, S.a[1].created = 200;
    SearchRow rows[2];
    unsigned total = game_search_list(&any, 0, 2, rows);
    printf("list=%u,%.3s;%.3s;\n", total, rows[0].id, rows[1].id);
    total = game_search_list(&any, 1, 2, rows);
    printf("page=%u,%.3s;%s\n", total, rows[0].id, rows[1].id);
    printf("past=%u\n", game_search_list(&any, 5, 2, rows));
    // a file cut short gives no list
    FILE *f = fopen(CACHE_FILE, "rb");
    static char buf[4096];
    size_t n = fread(buf, 1, sizeof buf, f);
    fclose(f);
    f = fopen(CACHE_FILE, "wb");
    fwrite(buf, 1, n - 5, f);
    fclose(f);
    S.n = 0, S.cap = 0, S.a = NULL, S.ht = NULL, S.ht_cap = 0;
    cache_load();
    printf("cut=%zu\n", S.n);
    return 0;
}
'''

EXPECTED = {
    'none': 'HHH;DDD;', 'title': 'HHH;', 'title_caps': 'HHH;', 'title_japanese': 'DDD;', 'title_absent': '', 'desc': 'HHH;',
    'desc_is_not_title': '', 'maker_name': 'HHH;', 'maker_id': 'DDD;', 'both': '',
    'kept': '7,20,1766182784,Two players welcome',
}


class CourseSearch(unittest.TestCase):
    out = None

    @classmethod
    def setUpClass(cls):
        if not ZIG.exists():
            raise unittest.SkipTest(f'{ZIG} is missing: run build-helper.cmd once')
        with tempfile.TemporaryDirectory() as tmp:
            t = Path(tmp)
            (t / 'h.c').write_text(HARNESS)
            exe = t / 'h.exe'
            # (--gc-sections: what search.c does with the game itself is never called, so it need not be linked)
            r = subprocess.run([str(ZIG), 'cc', '-target', 'x86_64-windows-gnu', '-O1', '-ffunction-sections', '-fdata-sections',
                                '-Wl,--gc-sections', '-D_CRT_RAND_S', f'-I{RECOMP}', f'-I{RECOMP / "runtime"}',
                                f'-I{RECOMP / "games" / "smm2" / "mods"}', str(t / 'h.c'), str(RECOMP / 'runtime' / 'net' / 'json.c'),
                                '-o', str(exe)], capture_output=True, text=True)
            assert r.returncode == 0, r.stderr
            r = subprocess.run([str(exe)], cwd=t, capture_output=True, encoding='utf-8', errors='replace')
            assert r.returncode == 0, f'harness exit {r.returncode}: {r.stderr}'
        cls.out = {}
        part = ''
        for line in r.stdout.splitlines():
            if line.startswith('['):
                part = line.strip('[]')
            elif '=' in line:
                k, v = line.split('=', 1)
                cls.out[part, k] = v

    def test_word_filters(self):
        for k, v in EXPECTED.items():
            with self.subTest(k):
                self.assertEqual(self.out['read', k], v)

    def test_the_file_keeps_everything(self):
        for k, v in EXPECTED.items():
            with self.subTest(k):
                self.assertEqual(self.out['from the file', k], v)

    def test_a_course_read_again_is_replaced(self):
        self.assertEqual(self.out['from the file', 'again'], '2,Renamed')

    def test_results_are_listed_newest_first_in_pages(self):
        self.assertEqual(self.out['from the file', 'list'], '2,DDD;HHH;')
        self.assertEqual(self.out['from the file', 'page'], '2,HHH;')
        self.assertEqual(self.out['from the file', 'past'], '2')

    def test_a_cut_file_is_not_used(self):
        self.assertEqual(self.out['from the file', 'cut'], '0')


if __name__ == '__main__':
    unittest.main()
