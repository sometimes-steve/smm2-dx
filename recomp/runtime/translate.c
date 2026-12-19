// Auto translate (dx-27, Experimental): choosing the model for a text, fetching it and keeping it loaded (runtime/translate.h). The engine is
// runtime/translate_bergamot.cpp, built only with `build-helper.cmd --translate`.
#include "translate.h"

#include <stdio.h>
#include <string.h>

#include "settings.h"

#ifdef SMM2DX_BERGAMOT
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <windows.h>

#include "mbedtls/sha256.h"
#include "net/http.h"
#include "paths.h"
#include "translate_manifest.h"

bool bergamot_load(const char *dir, char *err, size_t errcap);
void bergamot_unload(void);
bool bergamot_run(const char *in, char *out, size_t cap, double *ms, char *err, size_t errcap);

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;  // the loaded model: held while it loads and while it translates
static pthread_mutex_t s_meta = PTHREAD_MUTEX_INITIALIZER;  // s_text, s_err
static atomic_bool s_busy;
static atomic_ullong s_done, s_total;
static atomic_uint s_epoch;
static char s_text[160], s_err[200];
static const TranslatePair *s_loaded, *s_failed;

bool translate_built_in(void) { return true; }
unsigned translate_epoch(void) { return atomic_load(&s_epoch); }

static void set_text(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#include <stdarg.h>
static void set_text(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    pthread_mutex_lock(&s_meta);
    vsnprintf(s_text, sizeof s_text, fmt, ap);
    pthread_mutex_unlock(&s_meta);
    va_end(ap);
}
static void set_err(const char *m) {
    pthread_mutex_lock(&s_meta);
    snprintf(s_err, sizeof s_err, "%s", m);
    pthread_mutex_unlock(&s_meta);
}

void translate_status(TranslateStatus *s) {
    memset(s, 0, sizeof *s);
    s->busy = atomic_load(&s_busy);
    s->done = atomic_load(&s_done);
    s->total = atomic_load(&s_total);
    pthread_mutex_lock(&s_meta);
    snprintf(s->text, sizeof s->text, "%s", s_text);
    snprintf(s->error, sizeof s->error, "%s", s_err);
    pthread_mutex_unlock(&s_meta);
}

static void pair_dir(const TranslatePair *p, char *out, size_t n) { snprintf(out, n, "%s\\translate\\%s", rt_data_root(), p->folder); }

static bool file_has_size(const char *path, unsigned long long size) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &a)) return false;
    return (((unsigned long long)a.nFileSizeHigh << 32) | a.nFileSizeLow) == size;
}

static bool sha256_matches(const char *path, const char *hex) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    mbedtls_sha256_context c;
    mbedtls_sha256_init(&c);
    mbedtls_sha256_starts(&c, 0);
    static unsigned char buf[1 << 16];  // (one job at a time)
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) mbedtls_sha256_update(&c, buf, n);
    fclose(f);
    unsigned char d[32];
    mbedtls_sha256_finish(&c, d);
    mbedtls_sha256_free(&c);
    char h[65];
    for (int i = 0; i < 32; i++) snprintf(h + i * 2, 3, "%02x", d[i]);
    return !strcmp(h, hex);
}

static unsigned long long s_base;  // bytes of the earlier files of this model
static void on_progress(unsigned long long done, unsigned long long total, void *user) {
    (void)total, (void)user;
    atomic_store(&s_done, s_base + done);
}

// download what is missing (each file to a .part, checked against its pinned sha256, then renamed), then load the model
static void *job_thread(void *arg) {
    const TranslatePair *p = arg;
    char dir[600], path[700], part[720], root[600], err[200] = "";
    snprintf(root, sizeof root, "%s\\translate", rt_data_root());
    CreateDirectoryA(root, NULL);
    pair_dir(p, dir, sizeof dir);
    CreateDirectoryA(dir, NULL);
    unsigned long long total = 0;
    for (int i = 0; i < p->n; i++) total += p->f[i].size;
    atomic_store(&s_total, total);
    atomic_store(&s_done, 0);
    s_base = 0;
    bool ok = true;
    for (int i = 0; i < p->n && ok; i++) {
        const TranslateFile *f = &p->f[i];
        snprintf(path, sizeof path, "%s\\%s", dir, f->name);
        if (file_has_size(path, f->size)) {
            s_base += f->size;
            atomic_store(&s_done, s_base);
            continue;
        }
        snprintf(part, sizeof part, "%s.part", path);
        set_text("Downloading the %s model", p->label);
        HttpResponse r;
        int st = http_download(f->url, part, NULL, 30000, on_progress, NULL, NULL, &r);
        if (st != 200) {
            snprintf(err, sizeof err, "The %s model could not be downloaded (%s).", p->label, r.error[0] ? r.error : "the server said no");
            ok = false;
        } else if (!sha256_matches(part, f->sha256)) {
            DeleteFileA(part);
            snprintf(err, sizeof err, "The %s model's file %s did not match its checksum and was thrown away.", p->label, f->name);
            ok = false;
        } else {
            DeleteFileA(path);
            if (!MoveFileA(part, path)) {
                snprintf(err, sizeof err, "The %s model could not be saved.", p->label);
                ok = false;
            }
        }
        s_base += f->size;
        atomic_store(&s_done, s_base);
    }
    atomic_store(&s_total, 0);
    if (ok) {
        set_text("Loading the %s model", p->label);
        pthread_mutex_lock(&s_lock);
        s_loaded = NULL;
        ok = bergamot_load(dir, err, sizeof err);
        if (ok) s_loaded = p;
        pthread_mutex_unlock(&s_lock);
    }
    if (ok) {
        set_err("");
        set_text("%s to English is ready", p->label);
        atomic_fetch_add(&s_epoch, 1);
    } else {
        s_failed = p;
        set_err(err);
        set_text("");
    }
    atomic_store(&s_busy, false);
    return NULL;
}

static unsigned long long dir_bytes(const char *dir, bool remove) {
    char pat[700], f[760];
    snprintf(pat, sizeof pat, "%s\\*", dir);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    unsigned long long sum = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        sum += ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        snprintf(f, sizeof f, "%s\\%s", dir, fd.cFileName);
        if (remove) DeleteFileA(f);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return sum;
}

unsigned long long translate_model_bytes(void) {
    unsigned long long sum = 0;
    char dir[600];
    for (int i = 0; i < TRANSLATE_N_PAIRS; i++) pair_dir(&k_translate_pairs[i], dir, sizeof dir), sum += dir_bytes(dir, false);
    return sum;
}

bool translate_clear(void) {
    if (atomic_load(&s_busy)) return false;
    if (pthread_mutex_trylock(&s_lock)) return false;
    bergamot_unload();
    s_loaded = s_failed = NULL;
    pthread_mutex_unlock(&s_lock);
    char dir[600];
    for (int i = 0; i < TRANSLATE_N_PAIRS; i++) {
        pair_dir(&k_translate_pairs[i], dir, sizeof dir);
        dir_bytes(dir, true);
        RemoveDirectoryA(dir);
    }
    set_err("");
    set_text("");
    atomic_fetch_add(&s_epoch, 1);
    return true;
}

static void start_job(const TranslatePair *p) {
    if (atomic_exchange(&s_busy, true)) return;
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    set_err("");
    if (pthread_create(&t, &a, job_thread, (void *)p)) {
        set_err("Could not start the download.");
        atomic_store(&s_busy, false);
    }
    pthread_attr_destroy(&a);
}

static const TranslatePair *pair_to(const char *from, const char *to) {
    for (int i = 0; i < TRANSLATE_N_PAIRS; i++)
        if (!strcmp(k_translate_pairs[i].to, to) && (!from || !strcmp(k_translate_pairs[i].from, from))) return &k_translate_pairs[i];
    return NULL;
}

void translate_enable(void) {
    s_failed = NULL;
    set_err("");
    const char *tgt = settings_language();
    char t2[3];
    snprintf(t2, sizeof t2, "%.2s", tgt);
    const TranslatePair *p = pair_to(NULL, t2);  // (Japanese: the only pair for now)
    if (!p) {
        set_text("No model for %s yet", settings_language_name());
        return;
    }
    if (s_loaded != p) start_job(p);
}

void translate_startup(void) {
    if (g_settings.auto_translate) translate_enable();
}

// the language of a text by its script: kana is Japanese, hangul Korean, Han alone Chinese, Cyrillic Russian; "" when it is none of those
// (Latin-script languages can't be told apart this way, so they are left alone)
static const char *script_language(const char *s) {
    bool han = false, kana = false, hangul = false, cyr = false;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        uint32_t c;
        int n = *p < 0x80 ? 1 : (*p >> 5) == 6 ? 2 : (*p >> 4) == 14 ? 3 : (*p >> 3) == 30 ? 4 : 1;
        if (n == 1) { c = *p; }
        else if (n == 2) { c = ((p[0] & 0x1f) << 6) | (p[1] & 0x3f); }
        else if (n == 3) { c = ((p[0] & 0x0f) << 12) | ((p[1] & 0x3f) << 6) | (p[2] & 0x3f); }
        else { c = 0; }
        for (int i = 1; i < n; i++) if (!p[i]) { n = i; break; }
        if (c >= 0x3040 && c <= 0x30ff) kana = true;
        else if ((c >= 0xac00 && c <= 0xd7af) || (c >= 0x1100 && c <= 0x11ff) || (c >= 0x3130 && c <= 0x318f)) hangul = true;
        else if ((c >= 0x4e00 && c <= 0x9fff) || (c >= 0x3400 && c <= 0x4dbf)) han = true;
        else if (c >= 0x0400 && c <= 0x04ff) cyr = true;
        p += n;
    }
    return kana ? "ja" : hangul ? "ko" : han ? "zh" : cyr ? "ru" : "";
}

// what was translated already (a title is asked about every time a list or a page shows it): a ring of the last answers, keyed by the text
#define TR_CACHE 512
static struct { uint64_t key; char out[200]; bool has; } s_cache[TR_CACHE];
static unsigned s_cache_next;
static pthread_mutex_t s_cache_mu = PTHREAD_MUTEX_INITIALIZER;
static atomic_uint s_cache_epoch;  // (the cache is for one loaded model: it is emptied when another becomes ready)

static uint64_t text_key(const char *s) {
    uint64_t h = 1469598103934665603ull;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 1099511628211ull;
    return h | 1;
}

bool translate_for_display(const char *in, char *out, size_t cap) {
    if (!g_settings.auto_translate || !in || !*in) return false;
    char t2[3];
    snprintf(t2, sizeof t2, "%.2s", settings_language());
    const char *from = script_language(in);
    if (!strcmp(from, "zh") && !pair_to("zh", t2) && pair_to("ja", t2)) from = "ja";  // (Han alone: the Japanese model is the one there is)
    if (!*from || !strcmp(from, t2)) return false;
    const TranslatePair *p = pair_to(from, t2);
    if (!p || p == s_failed || atomic_load(&s_busy)) return false;
    if (s_loaded != p) {
        start_job(p);  // (the model of this text's language: fetched if it must be, loaded; the text is asked about again when it is ready)
        return false;
    }
    uint64_t key = text_key(in);
    unsigned ep = atomic_load(&s_epoch);
    pthread_mutex_lock(&s_cache_mu);
    if (atomic_load(&s_cache_epoch) != ep) memset(s_cache, 0, sizeof s_cache), atomic_store(&s_cache_epoch, ep);
    for (int i = 0; i < TR_CACHE; i++) {
        if (s_cache[i].key == key) {
            bool has = s_cache[i].has;
            if (has) snprintf(out, cap, "%s", s_cache[i].out);
            pthread_mutex_unlock(&s_cache_mu);
            return has;
        }
    }
    pthread_mutex_unlock(&s_cache_mu);
    if (pthread_mutex_trylock(&s_lock)) return false;
    char tmp[400], err[200];
    bool ok = bergamot_run(in, tmp, sizeof tmp, NULL, err, sizeof err);
    pthread_mutex_unlock(&s_lock);
    if (!ok) return false;
    bool has = strcmp(in, tmp) != 0;
    pthread_mutex_lock(&s_cache_mu);
    unsigned k = s_cache_next++ % TR_CACHE;
    s_cache[k].key = key, s_cache[k].has = has;
    snprintf(s_cache[k].out, sizeof s_cache[k].out, "%s", tmp);
    pthread_mutex_unlock(&s_cache_mu);
    if (has) snprintf(out, cap, "%s", tmp);
    return has;
}
#else
bool translate_built_in(void) { return false; }
unsigned translate_epoch(void) { return 0; }
void translate_status(TranslateStatus *s) {
    memset(s, 0, sizeof *s);
    snprintf(s->text, sizeof s->text, "Not in this build");
}
void translate_enable(void) {}
void translate_startup(void) {}
unsigned long long translate_model_bytes(void) { return 0; }
bool translate_clear(void) { return false; }
bool translate_for_display(const char *in, char *out, size_t cap) {
    (void)in, (void)out, (void)cap;
    return false;
}
#endif
