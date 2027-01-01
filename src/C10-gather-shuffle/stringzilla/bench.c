/* U6: StringZilla's sz_utf8_linebreaks_icelake (gathers a constant U+FFFD) vs broadcasting the table byte. */
#include <stringzilla/utf8_linebreaks/serial.h>
#include "bench.h"

typedef size_t (*fn)(char const *, size_t, size_t *, size_t);
size_t sz_gather(char const *, size_t, size_t *, size_t);
size_t sz_const(char const *, size_t, size_t *, size_t);
static const fn fns[] = {sz_gather, sz_const};
#define NF 2

typedef struct {
    const char *name;
    uint32_t lo, hi;
} text_t;
static const text_t texts[] = {
    {"ascii", 0x20, 0x7E}, {"cyrillic", 0x430, 0x44F}, {"cjk", 0x4E00, 0x9FFF}, {"emoji", 0x1F600, 0x1F64F}};

static size_t encode(uint8_t *p, uint32_t c) {
    if (c < 0x80) return p[0] = c, 1;
    if (c < 0x800) return p[0] = 0xC0 | c >> 6, p[1] = 0x80 | (c & 63), 2;
    if (c < 0x10000) return p[0] = 0xE0 | c >> 12, p[1] = 0x80 | (c >> 6 & 63), p[2] = 0x80 | (c & 63), 3;
    return p[0] = 0xF0 | c >> 18, p[1] = 0x80 | (c >> 12 & 63), p[2] = 0x80 | (c >> 6 & 63), p[3] = 0x80 | (c & 63), 4;
}

/* Words of `t` separated by spaces; with `every` set, one invalid 0xFF byte per `every` bytes on average. */
static void fill(uint8_t *p, size_t bytes, const text_t *t, size_t every) {
    size_t at = 0;
    while (at < bytes) {
        uint8_t code[4];
        size_t n = rnd() % 6 == 0 ? encode(code, ' ') : encode(code, t->lo + rnd() % (t->hi - t->lo + 1));
        if (at + n > bytes) p[at++] = ' ';
        else memcpy(p + at, code, n), at += n;
    }
    if (every)
        for (size_t i = 0; i < bytes; ++i)
            if (rnd() % every == 0) p[i] = 0xFF;
}

static unsigned long long cases, malformed_differs;
static size_t out[NF + 1][1 << 17];

static void check(const uint8_t *text, size_t length, size_t capacity, int valid) {
    size_t count[NF + 1];
    for (int v = 0; v < NF; ++v) count[v] = fns[v]((const char *)text, length, out[v], capacity);
    sz_size_t serial = 0;
    sz_utf8_linebreaks_serial((sz_cptr_t)text, length, out[NF], capacity, &serial, 0);
    count[NF] = serial;
    if (count[0] != count[1] || memcmp(out[0], out[1], count[0] * sizeof **out)) {
        printf("FAIL: variants differ, length %zu capacity %zu\n", length, capacity);
        exit(1);
    }
    int same = count[0] == count[NF] && !memcmp(out[0], out[NF], count[0] * sizeof **out);
    if (valid && !same) {
        printf("FAIL: differs from serial, length %zu capacity %zu\n", length, capacity);
        exit(1);
    }
    if (!valid) malformed_differs += !same;
    ++cases;
}

static void verify(void) {
    size_t usable;
    uint8_t *data = guarded(1 << 16, &usable);
    static const size_t everys[] = {0, 1, 2, 16, 64, 300};
    for (size_t t = 0; t < COUNT(texts); ++t)
        for (size_t e = 0; e < COUNT(everys); ++e) {
            for (size_t length = 0; length <= 400; ++length)
                for (size_t offset = 0; offset < 64; offset += 13) {
                    fill(data + offset, length, &texts[t], everys[e]);
                    check(data + offset, length, 4096, !everys[e]);
                    check(data + offset, length, length / 5, !everys[e]);
                    uint8_t *end = data + usable - length;
                    memmove(end, data + offset, length);
                    check(end, length, 4096, !everys[e]);
                }
            fill(data, 1 << 15, &texts[t], everys[e]);
            check(data, 1 << 15, 1 << 16, !everys[e]);
        }
    static const uint8_t extremes[] = {0x00, 0x7F, 0x80, 0xFF};
    for (size_t length = 0; length <= 300; ++length)
        for (size_t e = 0; e <= COUNT(extremes); ++e) {
            uint8_t *end = data + usable - length;
            for (size_t i = 0; i < length; ++i) end[i] = e < COUNT(extremes) ? extremes[e] : rnd();
            check(end, length, 4096, 0);
        }
    printf("PASS: %llu checks; %llu malformed inputs differ from serial in both variants\n", cases, malformed_differs);
}

static void bench(const text_t *t, size_t every, size_t length, size_t set) {
    size_t slot = (length + 63) / 64 * 64, slots = set / slot ? set / slot : 1;
    uint8_t *data = aligned_alloc(64, slots * slot);
    for (size_t i = 0; i < slots; ++i) fill(data + i * slot, length, t, every);
    uint32_t *order = malloc((slots + 4096) * 2 * sizeof *order);
    size_t m = visit_order(order, slots, 1);
    size_t reps = (1 << 21) / (m * length);
    if (reps < 1) reps = 1;
    double best[NF] = {1e30, 1e30};
    volatile size_t sink = 0;
    for (int round = 0; round < 9; ++round)
        for (int v = 0; v < NF; ++v) {
            double t0 = now_ns();
            for (size_t r = 0; r < reps; ++r)
                for (size_t i = 0; i < m; ++i)
                    sink += fns[v]((const char *)data + order[i] * slot, length, out[v], COUNT(out[v]));
            double ns = (now_ns() - t0) / (reps * m * length);
            if (ns < best[v]) best[v] = ns;
        }
    printf("time %-9s %6zu %8zu %8zu %8.3f %8.3f   %.3f\n", t->name, every, length, set >> 10, 1 / best[0], 1 / best[1],
           best[1] / best[0]);
    free(order), free(data);
}

int main(void) {
    printf("StringZilla: %s\n", SZ_REV);
    verify();
    static const size_t everys[] = {0, 16, 64, 256, 4096};
    static const size_t lens[] = {64, 128, 1024, 4096, 65536};
    puts("kind text      bad_1_in   len   set_KB   gather    const  (GB/s)  const/gather time");
    for (size_t t = 0; t < COUNT(texts); ++t)
        for (size_t e = 0; e < COUNT(everys); ++e) {
            for (size_t l = 0; l < COUNT(lens); ++l)
                bench(&texts[t], everys[e], lens[l], lens[l] > (16 << 10) ? lens[l] : 16 << 10);
            bench(&texts[t], everys[e], 4096, 16 << 20);
        }
    return 0;
}
