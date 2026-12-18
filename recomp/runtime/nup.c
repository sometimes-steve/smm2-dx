// Unpacking a .nup (NUP, the unencrypted NX package: github.com/a55uka/nup, SPEC.md) for games/smm2/setup.py, which
// reads its table itself and picks the packages (the base game, its update), then runs this program as
//
//     smm2-dx-runtime.exe --unpack-nup <file.nup> <out folder> <package index> [<package index> ...]
//
// Each package's exefs goes to <out>/exefs and its romfs to <out>/romfs, in the order given: a later package's files
// replace an earlier one's (the update over the base game, as the console layers them). Files are raw or one zstd frame
// (the zstd the runtime already has, zstd_lib.h); no keys anywhere. The table is bounds-checked here, and names are only
// labels: one that isn't a plain name ("", ".", "..", slashes, a drive) is refused. setup.py checks the table's SHA-256
// before, and each file's afterwards. Exit code 0: done; 1: an error, said on stderr in one line.
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "platform.h"  // (POSIX mkdir)
#include "zstd_lib.h"

#define NONE 0xFFFFFFFFu

typedef struct {
    FILE *f;
    uint64_t file_size;
    uint8_t *toc;
    uint64_t toc_size;
    uint64_t ndirs, nfiles, children_off, nchildren, pool_off, pool_size;
    uint32_t npackages;
    uint64_t files_written;
} Nup;

static int fail(const char *fmt, const char *a) {
    fprintf(stderr, "nup: ");
    fprintf(stderr, fmt, a ? a : "");
    fprintf(stderr, "\n");
    return 1;
}

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return rd32(p) | (uint64_t)rd32(p + 4) << 32; }

static bool read_at(FILE *f, uint64_t off, void *buf, size_t n) {
    return fseeko(f, (off_t)off, SEEK_SET) == 0 && fread(buf, 1, n, f) == n;
}

static int nup_open(Nup *n, const char *path) {
    memset(n, 0, sizeof *n);
    n->f = fopen(path, "rb");
    if (!n->f) return fail("can't open %s", path);
    uint8_t sb[0x80];
    if (fseeko(n->f, 0, SEEK_END) != 0) return fail("can't read %s", path);
    n->file_size = (uint64_t)ftello(n->f);
    if (!read_at(n->f, 0, sb, sizeof sb) || memcmp(sb, "NUP\x01", 4)) return fail("%s is not a .nup (version 1)", path);
    uint16_t header_size = (uint16_t)(sb[4] | sb[5] << 8);
    uint64_t toc_off = rd64(sb + 0x08), toc_size = rd64(sb + 0x10), blob_off = rd64(sb + 0x38), size = rd64(sb + 0x40);
    n->npackages = rd32(sb + 0x48);
    if (header_size < 0x80 || toc_off != header_size || rd32(sb + 0x4C) != 0 || blob_off % 16 || size != n->file_size ||
        toc_size < 0x30 || toc_size > (1ull << 30) || toc_off + toc_size > blob_off || blob_off > size || !n->npackages)
        return fail("%s: its header doesn't add up (the file may be incomplete)", path);
    n->toc_size = toc_size;
    n->toc = (uint8_t *)malloc(toc_size);
    if (!n->toc || !read_at(n->f, toc_off, n->toc, toc_size)) return fail("%s: can't read its table", path);
    const uint8_t *t = n->toc;
    n->ndirs = rd64(t + 0x08), n->nfiles = rd64(t + 0x10), n->pool_off = rd64(t + 0x18), n->pool_size = rd64(t + 0x20);
    uint64_t dirs_off = 0x30 + (uint64_t)n->npackages * 0x40;
    if (memcmp(t, "TOC\x01", 4) || rd32(t + 4) != n->npackages || n->ndirs > toc_size / 0x18 || n->nfiles > toc_size / 0x50 ||
        dirs_off + n->ndirs * 0x18 + n->nfiles * 0x50 > toc_size || n->pool_off > toc_size || n->pool_size > toc_size - n->pool_off)
        return fail("%s: its table doesn't add up", path);
    n->children_off = dirs_off + n->ndirs * 0x18 + n->nfiles * 0x50;
    n->nchildren = (toc_size - n->children_off) / 4;  // (an upper bound: each directory's range is checked against it)
    return 0;
}

static const uint8_t *dir_rec(const Nup *n, uint32_t i) { return n->toc + 0x30 + (uint64_t)n->npackages * 0x40 + (uint64_t)i * 0x18; }
static const uint8_t *file_rec(const Nup *n, uint64_t i) {
    return n->toc + 0x30 + (uint64_t)n->npackages * 0x40 + n->ndirs * 0x18 + i * 0x50;
}

// A node's name, checked to be a plain name (never a path): copied into out
static bool node_name(const Nup *n, const uint8_t *rec, char *out, size_t cap) {
    uint32_t off = rd32(rec), len = rd32(rec + 4);
    if (len == 0 || len >= cap || off > n->pool_size || len > n->pool_size - off) return false;
    memcpy(out, n->toc + n->pool_off + off, len);
    out[len] = 0;
    if (!strcmp(out, ".") || !strcmp(out, "..")) return false;
    for (uint32_t i = 0; i < len; i++)
        if ((unsigned char)out[i] < 0x20 || strchr("/\\:*?\"<>|", out[i])) return false;
    if (out[len - 1] == '.' || out[len - 1] == ' ') return false;  // (Windows drops them: another name than the table's)
    // Windows device names (CON, NUL, COM1, ... with or without an extension) open the device, not a file
    char stem[8] = {0};
    for (uint32_t i = 0; i < len && i < 7 && out[i] != '.'; i++) stem[i] = (char)((out[i] >= 'a' && out[i] <= 'z') ? out[i] - 32 : out[i]);
    if (!strcmp(stem, "CON") || !strcmp(stem, "PRN") || !strcmp(stem, "AUX") || !strcmp(stem, "NUL")) return false;
    if ((!strncmp(stem, "COM", 3) || !strncmp(stem, "LPT", 3)) && stem[3] >= '1' && stem[3] <= '9' && !stem[4]) return false;
    return true;
}

static int write_file(Nup *n, const uint8_t *fr, const char *path) {
    uint64_t size = rd64(fr + 0x08), off = rd64(fr + 0x10), stored = rd64(fr + 0x18);
    uint8_t codec = fr[0x40];
    if (codec > 1) return fail("%s: an unknown compression (a newer .nup?)", path);
    if (stored > n->file_size || off > n->file_size - stored || (codec == 0 && stored != size) || size > (16ull << 30))
        return fail("%s: its place in the .nup doesn't add up", path);
    FILE *o = fopen(path, "wb");
    if (!o) return fail("can't write %s", path);
    int rc = 0;
    if (codec == 0) {
        static uint8_t buf[8 << 20];
        if (stored && fseeko(n->f, (off_t)off, SEEK_SET) != 0) rc = fail("%s: can't read it from the .nup", path);
        for (uint64_t left = stored; !rc && left;) {
            size_t k = left < sizeof buf ? (size_t)left : sizeof buf;
            if (fread(buf, 1, k, n->f) != k) rc = fail("%s: the .nup is shorter than its table says", path);
            else if (fwrite(buf, 1, k, o) != k) rc = fail("can't write %s (is the disk full?)", path);
            left -= k;
        }
    } else {
        uint8_t *src = (uint8_t *)malloc(stored ? stored : 1), *dst = (uint8_t *)malloc(size ? size : 1);
        if (!src || !dst) rc = fail("%s: not enough memory to unpack it", path);
        else if (!read_at(n->f, off, src, stored)) rc = fail("%s: the .nup is shorter than its table says", path);
        else if (ZSTD_getFrameContentSize(src, stored) != size) rc = fail("%s: its compressed data doesn't match its size", path);
        else {
            size_t got = ZSTD_decompress(dst, size, src, stored);
            if (ZSTD_isError(got) || got != size) rc = fail("%s: its compressed data is damaged", path);
            else if (size && fwrite(dst, 1, size, o) != size) rc = fail("can't write %s (is the disk full?)", path);
        }
        free(src), free(dst);
    }
    if (fclose(o) != 0 && !rc) rc = fail("can't write %s (is the disk full?)", path);
    n->files_written++;
    return rc;
}

// The tree under directory d into the folder out (made if missing); depth: a guard against a table that loops
static int write_dir(Nup *n, uint32_t d, const char *out, int depth) {
    if (d >= n->ndirs || depth > 64) return fail("%s: the .nup's folder tree doesn't add up", out);
    if (mkdir(out, 0755) != 0 && errno != EEXIST) return fail("can't make the folder %s", out);
    const uint8_t *dr = dir_rec(n, d);
    uint64_t first = rd32(dr + 8), count = rd32(dr + 12);
    if (first > n->nchildren || count > n->nchildren - first) return fail("%s: the .nup's folder tree doesn't add up", out);
    for (uint64_t c = 0; c < count; c++) {
        uint32_t id = rd32(n->toc + n->children_off + (first + c) * 4);
        bool is_dir = id < n->ndirs;
        if (!is_dir && id - n->ndirs >= n->nfiles) return fail("%s: the .nup's folder tree doesn't add up", out);
        const uint8_t *rec = is_dir ? dir_rec(n, id) : file_rec(n, id - n->ndirs);
        char name[1024];
        if (!node_name(n, rec, name, sizeof name)) return fail("%s: a name in the .nup isn't a plain file name", out);
        size_t pl = strlen(out) + 1 + strlen(name) + 1;
        char *p = (char *)malloc(pl);
        if (!p) return fail("%s: out of memory", out);
        snprintf(p, pl, "%s\\%s", out, name);
        int rc = is_dir ? write_dir(n, id, p, depth + 1) : write_file(n, rec, p);
        free(p);
        if (rc) return rc;
    }
    return 0;
}

int nup_unpack_main(int argc, char **argv) {
    if (argc < 5) {
        fprintf(stderr, "usage: %s --unpack-nup <file.nup> <out folder> <package index> [<package index> ...]\n", argv[0]);
        return 1;
    }
    Nup n;
    int rc = nup_open(&n, argv[2]);
    const char *out = argv[3];
    if (!rc && mkdir(out, 0755) != 0 && errno != EEXIST) rc = fail("can't make the folder %s", out);
    for (int i = 4; !rc && i < argc; i++) {
        char *end;
        unsigned long pi = strtoul(argv[i], &end, 10);
        if (*end || pi >= n.npackages) { rc = fail("no package %s in the .nup", argv[i]); break; }
        const uint8_t *pk = n.toc + 0x30 + pi * 0x40;
        const char *sub[2] = {"exefs", "romfs"};
        for (int s = 0; !rc && s < 2; s++) {
            uint32_t d = rd32(pk + (s ? 0x10 : 0x0C));
            if (d == NONE) continue;
            size_t pl = strlen(out) + 8;
            char *p = (char *)malloc(pl);
            if (!p) { rc = fail("out of memory", NULL); break; }
            snprintf(p, pl, "%s\\%s", out, sub[s]);
            rc = write_dir(&n, d, p, 0);
            free(p);
        }
    }
    if (!rc) printf("nup: %llu files unpacked\n", (unsigned long long)n.files_written);
    if (n.f) fclose(n.f);
    free(n.toc);
    return rc;
}
