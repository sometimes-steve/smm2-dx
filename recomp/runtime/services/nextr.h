// Auto translate (dx-27, Experimental): putting translated course titles into OpenCourse World's course lists, for services/ssl.c. Header-only
// so recomp/tools/test_course_titles.py can build it on its own (no game, no mbedTLS).
//
// A course list answer (the Courses lists of Course World: Hot, Popular, New, a search) is an RMC response (u32 size, u8 protocol 0x73, u8 success,
// u32 call id, u32 method id, then) u32 count and per course a structure: u8 version, u32 length of what follows, then u64 data id, the maker code
// (u16 length 10, nine characters, a NUL), 8 bytes, the title (u16 length with the NUL, UTF-8, a NUL), the description (the same) and the rest.
// (Seen in a capture of Hot Courses, 50 courses to the answer, the structures filling the message to its end; what follows them, if anything, is kept.)
//
//   ntr_swap_in   one whole answer in, the same answer out with each title the callback translates and description the callback translates replaced by "[文A] " (title) or "[Auto-translated] " (description) and the translation,
//                 the structure's length and the message's size corrected. The new size has to stay between min_total and max_total (what the
//                 packets it was in can carry: services/ssl.c repacks it into the same number of packets): titles are put back to the
//                 original, the ones that move the size most first, until it does. 0 when the answer is not one it knows, nothing was
//                 translated, or it could not be made to fit (it then goes to the game as it is).
#ifndef NEXTR_H
#define NEXTR_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NTR_PROTO_DATASTORE 0x73
#define NTR_MARK_TITLE "[\xe6\x96\x87" "A] "  // [文A], the translate logo (the game's font has it; some symbols, 🌐 for one, blank the whole title)
#define NTR_MARK_DESC "[Auto-translated] "  // (descriptions have room for words)
#define NTR_TITLE_CHARS 32   // the game's titles are at most this many characters
#define NTR_DESC_CHARS 75    // and descriptions this many
#define NTR_MAX_BYTES (NTR_DESC_CHARS * 4 + 1)
#define NTR_MAX_COURSES 1000

typedef bool (*NtrTranslate)(const char *in, char *out, size_t cap, void *user);

static inline uint32_t ntr_rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint16_t ntr_rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline void ntr_wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }

// the length of the UTF-8 character at s[i] (0: not valid)
static inline size_t ntr_char(const uint8_t *s, size_t len, size_t i) {
    uint8_t b = s[i];
    size_t n = b < 0x80 ? 1 : (b >> 5) == 6 ? 2 : (b >> 4) == 14 ? 3 : (b >> 3) == 30 ? 4 : 0;
    if (!n || i + n > len) return 0;
    for (size_t k = 1; k < n; k++)
        if ((s[i + k] & 0xc0) != 0x80) return 0;
    return n;
}

// What goes in: the mark and the translation, control characters as spaces, cut at max_chars characters. Returns the bytes (no NUL); 0 when the
// translation is empty or not UTF-8.
static inline size_t ntr_make_text(const char *mark, const char *tr, size_t max_chars, char *out, size_t cap) {
    size_t ml = strlen(mark), w = ml, chars = 0;
    for (size_t i = 0, k; i < ml; i += k) k = ntr_char((const uint8_t *)mark, ml, i), chars++;  // (the mark counts in characters, not bytes)
    if (cap < max_chars * 4 + 1) return 0;
    memcpy(out, mark, ml);
    size_t len = strlen(tr);
    for (size_t i = 0, n; i < len; i += n) {
        if (!(n = ntr_char((const uint8_t *)tr, len, i))) return 0;
        if (chars >= max_chars) break;
        if (n == 1 && (uint8_t)tr[i] < 0x20) out[w++] = ' ';
        else memcpy(out + w, tr + i, n), w += n;
        chars++;
    }
    while (w > ml && out[w - 1] == ' ') w--;
    return w > ml ? w : 0;
}

// one string of a course (the title, the description): where its u16 length is in the course's content, its length with the NUL before and after
typedef struct { size_t at, old_len, new_len; char text[NTR_MAX_BYTES]; bool use; } NtrField;
typedef struct { size_t pos, len; NtrField f[2]; } NtrRec;  // (pos / len: the course's structure header in the message and the length it holds)

static inline size_t ntr_swap_in(const uint8_t *in, size_t n, uint8_t *out, size_t cap, size_t min_total, size_t max_total, NtrTranslate fn, void *user,
                                 int *changed) {
    static const size_t LIM[2] = {NTR_TITLE_CHARS, NTR_DESC_CHARS};
    *changed = 0;
    if (n < 18 || ntr_rd32(in) != n - 4 || in[4] != NTR_PROTO_DATASTORE || in[5] != 1) return 0;
    size_t count = ntr_rd32(in + 14);
    if (count == 0 || count > NTR_MAX_COURSES) return 0;
    NtrRec *rec = (NtrRec *)calloc(count, sizeof *rec);
    if (!rec) return 0;
    size_t pos = 18, total = n, ntr = 0, w = 0;
    for (size_t r = 0; r < count; r++) {  // (every course must be laid out as above, or the answer is left alone)
        if (pos + 5 > n) goto bad;
        size_t len = ntr_rd32(in + pos + 1);
        if (pos + 5 + len > n) goto bad;
        const uint8_t *c = in + pos + 5;
        size_t o = 8;
        if (o + 2 > len || ntr_rd16(c + o) != 10) goto bad;
        o += 12 + 8;
        rec[r].pos = pos, rec[r].len = len;
        for (int k = 0; k < 2; k++) {
            if (o + 2 > len) goto bad;
            size_t tl = ntr_rd16(c + o);
            if (o + 2 + tl > len || (tl && c[o + 2 + tl - 1] != 0)) goto bad;  // (an empty text has length 0: no NUL)
            NtrField *f = &rec[r].f[k];
            f->at = o, f->old_len = tl;
            char tr[NTR_MAX_BYTES * 3];
            tr[0] = 0;
            if (tl > 1 && tl <= NTR_MAX_BYTES * 3 && fn((const char *)c + o + 2, tr, sizeof tr, user) && strcmp(tr, (const char *)c + o + 2)) {
                size_t b = ntr_make_text(k ? NTR_MARK_DESC : NTR_MARK_TITLE, tr, LIM[k], f->text, sizeof f->text);
                if (b) f->new_len = b + 1, f->use = true, total = total - tl + f->new_len, ntr++;
            }
            o += 2 + tl;
        }
        pos += 5 + len;
    }
    size_t after = pos;  // (what follows the courses, if anything, goes on unchanged)
    if (pos > n) goto bad;
    // the packets the answer comes in have room for a size between min_total and max_total: texts go back to what they were until it fits
    while (ntr && (total > max_total || total < min_total)) {
        NtrField *best = NULL;
        long bd = 0;
        for (size_t r = 0; r < count; r++)
            for (int k = 0; k < 2; k++) {
                NtrField *f = &rec[r].f[k];
                if (!f->use) continue;
                long d = (long)f->new_len - (long)f->old_len;
                if (total > max_total ? d > bd : d < bd) bd = d, best = f;
            }
        if (!best) break;
        total = total - best->new_len + best->old_len;
        best->use = false, ntr--;
    }
    if (!ntr || total > max_total || total < min_total || total > cap) goto bad;
    memcpy(out, in, 18), w = 18;
    for (size_t r = 0; r < count; r++) {
        const NtrRec *q = &rec[r];
        const uint8_t *c = in + q->pos + 5;
        size_t start = w, from = 0;
        memcpy(out + w, in + q->pos, 5), w += 5;
        for (int k = 0; k < 2; k++) {
            const NtrField *f = &q->f[k];
            if (!f->use) continue;
            memcpy(out + w, c + from, f->at - from), w += f->at - from;
            out[w] = (uint8_t)f->new_len, out[w + 1] = (uint8_t)(f->new_len >> 8);
            memcpy(out + w + 2, f->text, f->new_len - 1), out[w + 2 + f->new_len - 1] = 0;
            w += 2 + f->new_len;
            from = f->at + 2 + f->old_len;
            (*changed)++;
        }
        memcpy(out + w, c + from, q->len - from), w += q->len - from;
        ntr_wr32(out + start + 1, (uint32_t)(w - start - 5));  // (the structure's length, with the changes)
    }
    memcpy(out + w, in + after, n - after), w += n - after;
    ntr_wr32(out, (uint32_t)(w - 4));
    free(rec);
    return w;
bad:
    free(rec);
    return 0;
}

#endif
