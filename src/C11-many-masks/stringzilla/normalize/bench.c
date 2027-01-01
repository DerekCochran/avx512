/* StringZilla's normalization lead classifier as shipped, without `&0x3F`, and inlined. */
#include <stringzilla/utf8_normalize/serial.h>
#include "bench.h"

typedef char const *(*fn)(char const *, size_t, sz_normal_form_t);
#define DECLARE(v) \
    char const *v##_icelake(char const *, size_t, sz_normal_form_t); \
    char const *v##_skylake(char const *, size_t, sz_normal_form_t);
DECLARE(base)
DECLARE(noand)
DECLARE(inl)
DECLARE(reload)
#define NV 4
static const fn fns[2][NV] = {{base_icelake, noand_icelake, inl_icelake, reload_icelake},
                              {base_skylake, noand_skylake, inl_skylake, reload_skylake}};
static const char *const isas[2] = {"icelake", "skylake"};

static const sz_normal_form_t forms[] = {sz_normal_form_nfc_k, sz_normal_form_nfd_k, sz_normal_form_nfkc_k,
                                         sz_normal_form_nfkd_k, sz_normal_form_nfkc_casefold_k};
static const char *const form_names[] = {"nfc", "nfd", "nfkc", "nfkd", "casefold"};

typedef struct {
    uint32_t lo, hi;
    int weight;
} range_t;
typedef struct {
    const char *name;
    range_t ranges[5];
} text_t;

static const text_t texts[] = {
    {"ascii", {{0x61, 0x7A, 6}, {0x20, 0x20, 1}}},
    {"latin1", {{0x61, 0x7A, 5}, {0xE0, 0xF6, 2}, {0x20, 0x20, 1}}},
    {"cyrillic", {{0x430, 0x44F, 6}, {0x20, 0x20, 1}}},
    {"greek", {{0x3B1, 0x3C9, 6}, {0x20, 0x20, 1}}},
    {"cjk", {{0x4E00, 0x9FFF, 1}}},
    {"hangul", {{0xAC00, 0xD7A3, 1}}},
    {"combining", {{0x61, 0x7A, 4}, {0x300, 0x36F, 1}}},
    {"sparse", {{0x430, 0x44F, 200}, {0x301, 0x301, 1}, {0x20, 0x20, 30}}},
};

static size_t encode(uint8_t *p, uint32_t c) {
    if (c < 0x80) return p[0] = c, 1;
    if (c < 0x800) return p[0] = 0xC0 | c >> 6, p[1] = 0x80 | (c & 63), 2;
    return p[0] = 0xE0 | c >> 12, p[1] = 0x80 | (c >> 6 & 63), p[2] = 0x80 | (c & 63), 3;
}

/* Exactly `bytes` of valid UTF-8, padded with spaces where a codepoint would not fit. */
static void fill(uint8_t *p, size_t bytes, const text_t *t) {
    int total = 0;
    for (int r = 0; r < 5; ++r) total += t->ranges[r].weight;
    size_t at = 0;
    while (at < bytes) {
        int pick = rnd() % total, r = 0;
        while (pick >= t->ranges[r].weight) pick -= t->ranges[r++].weight;
        uint8_t code[3];
        size_t n = encode(code, t->ranges[r].lo + rnd() % (t->ranges[r].hi - t->ranges[r].lo + 1));
        if (at + n > bytes) p[at++] = ' ';
        else memcpy(p + at, code, n), at += n;
    }
}

static char const *serial(uint8_t const *text, size_t length, sz_normal_form_t form) {
    sz_cptr_t match = 0;
    sz_utf8_find_denormalized_serial((sz_cptr_t)text, length, form, &match, STRINGZILLA_NULL);
    return match;
}

static unsigned long long cases, malformed_differs;

static void check(const uint8_t *text, size_t length, int valid) {
    for (size_t f = 0; f < COUNT(forms); ++f) {
        char const *expected = serial(text, length, forms[f]);
        for (int isa = 0; isa < 2; ++isa) {
            char const *first = fns[isa][0]((char const *)text, length, forms[f]);
            for (int v = 1; v < NV; ++v)
                if (fns[isa][v]((char const *)text, length, forms[f]) != first) {
                    printf("FAIL: %s variant %d differs, length %zu form %s\n", isas[isa], v, length, form_names[f]);
                    exit(1);
                }
            if (valid && first != expected) {
                printf("FAIL: %s differs from serial, length %zu form %s\n", isas[isa], length, form_names[f]);
                exit(1);
            }
            if (!valid) malformed_differs += first != expected;
            ++cases;
        }
    }
}

static void verify(void) {
    size_t usable;
    uint8_t *data = guarded(1 << 16, &usable);
    for (size_t t = 0; t < COUNT(texts); ++t)
        for (size_t length = 0; length <= 400; ++length)
            for (size_t offset = 0; offset < 64; offset += 9) {
                fill(data + offset, length, &texts[t]);
                check(data + offset, length, 1);
                uint8_t *end = data + usable - length;
                memmove(end, data + offset, length);
                check(end, length, 1);
            }
    for (size_t t = 0; t < COUNT(texts); ++t) fill(data, 1 << 15, &texts[t]), check(data, 1 << 15, 1);
    static const uint8_t extremes[] = {0x00, 0x7F, 0x80, 0xFF};
    for (size_t length = 0; length <= 300; ++length)
        for (size_t e = 0; e <= COUNT(extremes); ++e) {
            uint8_t *end = data + usable - length;
            for (size_t i = 0; i < length; ++i) end[i] = e < COUNT(extremes) ? extremes[e] : rnd();
            check(end, length, 0);
        }
    printf("PASS: %llu checks; %llu malformed-input results differ from serial in every variant\n", cases,
           malformed_differs);
}

/* Only inputs with no violation are timed, so every call scans the whole buffer. */
static void bench(int isa, const text_t *t, int f, size_t length, size_t set) {
    size_t slot = (length + 63) / 64 * 64, slots = set / slot ? set / slot : 1;
    uint8_t *data = aligned_alloc(64, slots * slot);
    for (size_t i = 0; i < slots; ++i) {
        fill(data + i * slot, length, t);
        if (serial(data + i * slot, length, forms[f])) {
            free(data);
            return;
        }
    }
    uint32_t *order = malloc((slots + 4096) * 2 * sizeof *order);
    size_t m = visit_order(order, slots, 1);
    size_t reps = (1 << 22) / (m * length);
    if (reps < 1) reps = 1;
    double best[NV] = {1e30, 1e30, 1e30, 1e30};
    volatile uintptr_t sink = 0;
    for (int round = 0; round < 11; ++round)
        for (int v = 0; v < NV; ++v) {
            double t0 = now_ns();
            for (size_t r = 0; r < reps; ++r)
                for (size_t i = 0; i < m; ++i)
                    sink += (uintptr_t)fns[isa][v]((char const *)data + order[i] * slot, length, forms[f]);
            double ns = (now_ns() - t0) / (reps * m * length);
            if (ns < best[v]) best[v] = ns;
        }
    printf("time %s %-9s %-4s %7zu %6zu %8.2f %8.2f %8.2f %8.2f   %.3f %.3f %.3f\n", isas[isa], t->name,
           form_names[f], length, set >> 10, 1 / best[0], 1 / best[1], 1 / best[2], 1 / best[3], best[1] / best[0],
           best[2] / best[0], best[3] / best[2]);
    free(order), free(data);
}

int main(void) {
    printf("StringZilla: %s\n", SZ_REV);
    verify();
    static const size_t lens[] = {64, 128, 256, 1024, 4096, 65536};
    puts("kind isa text form len set_KB | base noand inline reload (GB/s) | time: noand/base inline/base reload/inline");
    for (int isa = 0; isa < 2; ++isa)
        for (size_t t = 0; t < COUNT(texts); ++t)
            for (int f = 0; f < 2; ++f) {
                for (size_t l = 0; l < COUNT(lens); ++l)
                    bench(isa, &texts[t], f, lens[l], lens[l] > (16 << 10) ? lens[l] : 16 << 10);
                bench(isa, &texts[t], f, 4096, 16 << 20);
            }
    return 0;
}
