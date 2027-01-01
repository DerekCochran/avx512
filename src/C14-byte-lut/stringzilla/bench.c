/* C14 on StringZilla's UTF-8 segmenters and delimiter search: its byte-table lookups vs the register forms. */
#include <stringzilla/utf8_graphemes/serial.h>
#include <stringzilla/utf8_sentences/serial.h>
#include <stringzilla/utf8_tokens/serial.h>
#include <stringzilla/utf8_wordbreaks/serial.h>
#include "bench.h"

typedef size_t (*fn)(char const *, size_t, size_t *, size_t *, size_t);
#define D(name) size_t name(char const *, size_t, size_t *, size_t *, size_t);
D(g_base) D(g_ascii) D(g_lut) D(s_base) D(s_ascii) D(s_lut)
D(w_base) D(w_ascii) D(w_lut) D(d_base) D(d_lut) D(d_bytes)

#define NF 4
#define NV 3
static const fn fns[NF][NV] = {{g_base, g_ascii, g_lut}, {s_base, s_ascii, s_lut},
                               {w_base, w_ascii, w_lut}, {d_base, d_lut, d_bytes}};
static const char *families[NF] = {"graphemes", "sentences", "words", "delimiters"};
static const char *variants[NF][NV] = {{"base", "ascii128", "lut256"}, {"base", "ascii128", "lut256"},
                                       {"base", "ascii128", "lut256"}, {"base", "lut256", "bytes256"}};

typedef struct {
    const char *name;
    uint32_t lo, hi;
    unsigned ascii_in; /* one ASCII letter per this many letters; 0 = none */
} text_t;
static const text_t texts[] = {{"ascii", 0x61, 0x7A, 0},        {"rare2", 0xE0, 0xFF, 1},
                               {"latin", 0xE0, 0xFF, 4},        {"cyrillic", 0x430, 0x44F, 0},
                               {"devanagari", 0x905, 0x939, 0}, {"cjk", 0x4E00, 0x9FFF, 0},
                               {"emoji", 0x1F600, 0x1F64F, 0}};

static size_t encode(uint8_t *p, uint32_t c) {
    if (c < 0x80) return p[0] = c, 1;
    if (c < 0x800) return p[0] = 0xC0 | c >> 6, p[1] = 0x80 | (c & 63), 2;
    if (c < 0x10000) return p[0] = 0xE0 | c >> 12, p[1] = 0x80 | (c >> 6 & 63), p[2] = 0x80 | (c & 63), 3;
    return p[0] = 0xF0 | c >> 18, p[1] = 0x80 | (c >> 12 & 63), p[2] = 0x80 | (c >> 6 & 63), p[3] = 0x80 | (c & 63), 4;
}

/* Words with spaces and full stops. "rare2" is ASCII with one non-ASCII letter in 64; "latin" has one in four.
 * With `bad`, one invalid 0xFF byte per `bad` bytes on average. */
static void fill(uint8_t *p, size_t bytes, const text_t *t, size_t bad) {
    size_t at = 0;
    while (at < bytes) {
        uint8_t code[4];
        uint32_t c = t->lo + rnd() % (t->hi - t->lo + 1);
        if (t->ascii_in == 1 && rnd() % 64) c = 'a' + rnd() % 26;
        if (t->ascii_in == 4 && rnd() % 4) c = 'a' + rnd() % 26;
        if (rnd() % 6 == 0) c = ' ';
        if (rnd() % 40 == 0) c = '.';
        size_t n = encode(code, c);
        if (at + n > bytes) p[at++] = ' ';
        else memcpy(p + at, code, n), at += n;
    }
    if (bad)
        for (size_t i = 0; i < bytes; ++i)
            if (rnd() % bad == 0) p[i] = 0xFF;
}

enum { CAP = 1 << 17 };
static size_t out[2][CAP], extra[2][CAP];
static unsigned long long cases, differs[NF];

static size_t serial(int f, const char *text, size_t length, size_t capacity) {
    sz_size_t count = 0, consumed = 0;
    if (f == 0) sz_utf8_graphemes_serial(text, length, out[1], capacity, &count, 0);
    else if (f == 1) sz_utf8_sentences_serial(text, length, out[1], capacity, &count, 0);
    else if (f == 2) sz_utf8_wordbreaks_serial(text, length, out[1], capacity, &count, 0);
    else sz_utf8_delimiters_serial(text, length, out[1], extra[1], capacity, &count, &consumed, 0);
    return count;
}

static int same(int f, size_t a, size_t b) {
    return a == b && !memcmp(out[0], out[1], a * sizeof **out) &&
           (f != 3 || !memcmp(extra[0], extra[1], a * sizeof **out));
}

/* Every variant must equal the base kernel; on valid text the base must equal serial. */
static void check(const uint8_t *text, size_t length, size_t capacity, int valid) {
    const char *t = (const char *)text;
    for (int f = 0; f < NF; ++f) {
        size_t base = fns[f][0](t, length, out[0], extra[0], capacity);
        for (int v = 1; v < NV; ++v) {
            size_t got = fns[f][v](t, length, out[1], extra[1], capacity);
            if (!same(f, base, got))
                printf("FAIL: %s %s differs from base, length %zu capacity %zu\n", families[f], variants[f][v], length,
                       capacity),
                    exit(1);
        }
        if (!same(f, base, serial(f, t, length, capacity))) {
            if (valid)
                printf("FAIL: %s differs from serial, length %zu capacity %zu\n", families[f], length, capacity), exit(1);
            ++differs[f];
        }
    }
    ++cases;
}

static void verify(void) {
    size_t usable;
    uint8_t *data = guarded(1 << 16, &usable);
    static const size_t bads[] = {0, 2, 16, 300};
    for (size_t t = 0; t < COUNT(texts); ++t)
        for (size_t e = 0; e < COUNT(bads); ++e) {
            for (size_t length = 0; length <= 300; ++length)
                for (size_t offset = 0; offset < 64; offset += 13) {
                    uint8_t *end = data + usable - length;
                    fill(data + offset, length, &texts[t], bads[e]);
                    check(data + offset, length, 4096, !bads[e]);
                    check(data + offset, length, length / 5 + 1, !bads[e]);
                    memmove(end, data + offset, length);
                    check(end, length, 4096, !bads[e]);
                }
            fill(data, 1 << 15, &texts[t], bads[e]);
            check(data, 1 << 15, CAP, !bads[e]);
        }
    /* Every ASCII byte, every two-byte codepoint, and every high byte of the BMP. */
    size_t at = 0;
    for (uint32_t c = 0; c < 0x800; ++c) at += encode(data + at, c);
    for (uint32_t c = 0x800; c < 0x10000; c += 61)
        if (c < 0xD800 || c > 0xDFFF) at += encode(data + at, c);
    check(data, at, CAP, 1);
    static const uint8_t extremes[] = {0x00, 0x7F, 0x80, 0xFF};
    for (size_t length = 0; length <= 300; ++length)
        for (size_t e = 0; e <= COUNT(extremes); ++e) {
            uint8_t *end = data + usable - length;
            for (size_t i = 0; i < length; ++i) end[i] = e < COUNT(extremes) ? extremes[e] : rnd();
            check(end, length, 4096, 0);
        }
    printf("PASS: %llu inputs; variants equal the base kernel\n", cases);
    printf("malformed inputs where the base kernel differs from serial:");
    for (int f = 0; f < NF; ++f) printf(" %s %llu", families[f], differs[f]);
    puts("");
}

static void bench(int f, const text_t *t, size_t length, size_t set) {
    size_t slot = (length + 63) / 64 * 64, slots = set / slot ? set / slot : 1;
    uint8_t *data = aligned_alloc(64, slots * slot);
    for (size_t i = 0; i < slots; ++i) fill(data + i * slot, length, t, 0);
    uint32_t *order = malloc((slots + 4096) * 2 * sizeof *order);
    size_t m = visit_order(order, slots, 1);
    size_t reps = (1 << 20) / (m * length);
    if (reps < 1) reps = 1;
    double best[NV] = {1e30, 1e30, 1e30};
    volatile size_t sink = 0;
    for (int round = 0; round < 7; ++round)
        for (int v = 0; v < NV; ++v) {
            double t0 = now_ns();
            for (size_t r = 0; r < reps; ++r)
                for (size_t i = 0; i < m; ++i)
                    sink += fns[f][v]((const char *)data + order[i] * slot, length, out[0], extra[0], CAP);
            double ns = (now_ns() - t0) / (reps * m * length);
            if (ns < best[v]) best[v] = ns;
        }
    printf("time %-10s %-10s %6zu %8zu %8.3f %6.3f %6.3f\n", families[f], t->name, length, set >> 10, 1 / best[0],
           best[1] / best[0], best[2] / best[0]);
    free(order), free(data);
}

int main(void) {
    printf("StringZilla: %s\n", SZ_REV);
    verify();
    static const size_t lens[] = {16, 64, 128, 1024, 4096, 65536};
    puts("kind family     text          len   set_KB  base_GB/s  v1/base  v2/base (time)");
    for (int f = 0; f < NF; ++f) {
        printf("variants %s: %s %s\n", families[f], variants[f][1], variants[f][2]);
        for (size_t t = 0; t < COUNT(texts); ++t) {
            for (size_t l = 0; l < COUNT(lens); ++l)
                bench(f, &texts[t], lens[l], lens[l] > (16 << 10) ? lens[l] : 16 << 10);
            bench(f, &texts[t], 4096, 16 << 20);
        }
    }
    return 0;
}
