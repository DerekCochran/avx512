/* C11: (a) 8-19 per-codepoint class masks; (b) permutex2var lookup cascades with the table hoisted
 * out of the loop or reloaded in it, beside 0-32 live vectors. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define AI static inline __attribute__((always_inline))

/* ---- (a) class masks ---- */

enum { PEXT, COMPRESS, BYTES };

/* Boundary before a codepoint start unless some rule k < n/2 joins it to the previous codepoint:
 * previous class k and current class n/2+k or k+1. `text` supplies starts, `cls` one class id per
 * byte (ignored on continuation bytes). One u64 of byte-lane boundaries per 64 B window; windows
 * are independent. */
AI uint64_t window(__m512i text, __m512i cls, uint64_t load, const int n, const int rules,
                   const int how) {
    uint64_t starts = _mm512_cmpge_epi8_mask(text, _mm512_set1_epi8(-64)) & load;
    uint64_t m[20];
    if (how == BYTES) {
#pragma GCC unroll 20
        for (int c = 0; c < n; ++c) m[c] = _mm512_mask_cmpeq_epi8_mask(starts, cls, _mm512_set1_epi8(c));
    } else if (how == PEXT) {
#pragma GCC unroll 20
        for (int c = 0; c < n; ++c)
            m[c] = _pext_u64(_mm512_cmpeq_epi8_mask(cls, _mm512_set1_epi8(c)), starts);
    } else {
        __m512i dense = _mm512_maskz_compress_epi8(starts, cls);
#pragma GCC unroll 20
        for (int c = 0; c < n; ++c) m[c] = _mm512_cmpeq_epi8_mask(dense, _mm512_set1_epi8(c));
    }
    uint64_t join = 0;
#pragma GCC unroll 20
    for (int k = 0; k < rules; ++k) {
        uint64_t prev = m[k] << 1;
        /* Byte space: the carry runs over continuation bytes to the next start. */
        if (how == BYTES) prev += ~starts;
        join |= prev & (m[(n / 2 + k) % n] | m[(k + 1) % n]);
    }
    if (how == BYTES) return starts & ~join;
    uint64_t valid = _bzhi_u64(~0ULL, _mm_popcnt_u64(starts));
    return _pdep_u64(valid & ~join, starts);
}

AI uint64_t classify(const uint8_t *t, const uint8_t *c, size_t len, uint64_t *out, const int n,
                     const int rules, const int how) {
    uint64_t sum = 0;
    size_t i = 0;
    for (; i + 64 <= len; i += 64) {
        uint64_t b = window(_mm512_loadu_si512(t + i), _mm512_loadu_si512(c + i), ~0ULL, n, rules, how);
        out[i / 64] = b, sum += b;
    }
    if (i < len) {
        uint64_t load = ~0ULL >> (64 - (len - i));
        uint64_t b = window(_mm512_maskz_loadu_epi8(load, t + i), _mm512_maskz_loadu_epi8(load, c + i), load,
                            n, rules, how);
        out[i / 64] = b, sum += b;
    }
    return sum;
}

typedef uint64_t (*mfn)(const uint8_t *, const uint8_t *, size_t, uint64_t *);
#define MV(n, r, h, how)                                                                           \
    NI uint64_t h##n##_##r(const uint8_t *t, const uint8_t *c, size_t len, uint64_t *out) {        \
        return classify(t, c, len, out, n, r, how);                                                \
    }
#define MN(n, r) MV(n, r, pext, PEXT) MV(n, r, compress, COMPRESS) MV(n, r, bytes, BYTES)
MN(8, 4) MN(8, 8)
MN(12, 6) MN(12, 12)
MN(16, 8) MN(16, 16)
MN(19, 9) MN(19, 19)
/* {classes, rules}: half or all of the classes appear as the "previous" side. */
static const int CFG[][2] = {{8, 4},  {8, 8},   {12, 6}, {12, 12},
                             {16, 8}, {16, 16}, {19, 9}, {19, 19}};
#define MR(n, r) {pext##n##_##r, compress##n##_##r, bytes##n##_##r}
static const mfn mfns[COUNT(CFG)][3] = {MR(8, 4),  MR(8, 8),   MR(12, 6), MR(12, 12),
                                        MR(16, 8), MR(16, 16), MR(19, 9), MR(19, 19)};
static const char *DENS[] = {"ascii", "two", "three", "mixed"};

/* UTF-8-shaped bytes: every codepoint 1, 2 or 3 bytes (kind 0-2) or a random 1-4 (kind 3).
 * Classes repeat often enough that every rule fires. */
static void fill(uint8_t *t, uint8_t *c, size_t size, int kind, int n) {
    for (size_t i = 0; i < size;) {
        int w = 1 + (kind < 3 ? kind : (int)(rnd() % 4));
        for (int j = 0; j < w && i < size; ++j, ++i) {
            t[i] = j ? 0x80 | (rnd() & 63) : w == 1 ? rnd() & 127 : (0xC0 + (w - 2) * 32) | (rnd() & 15);
            c[i] = rnd() % n;
        }
    }
}

static uint64_t scalar_window(const uint8_t *t, const uint8_t *c, size_t len, int n, int rules) {
    uint64_t b = 0;
    int prev = -1;
    for (size_t i = 0; i < len; ++i) {
        if ((t[i] & 0xC0) == 0x80) continue;
        int join = 0;
        for (int k = 0; k < rules; ++k) join |= prev == k && (c[i] == (n / 2 + k) % n || c[i] == (k + 1) % n);
        if (!join) b |= 1ULL << i;
        prev = c[i];
    }
    return b;
}

static unsigned long long cases;

static void expect_masks(const uint8_t *t, const uint8_t *c, size_t len, int ni) {
    static uint64_t got[128], want[128];
    uint64_t ws = 0;
    for (size_t i = 0; i < len; i += 64)
        ws += want[i / 64] = scalar_window(t + i, c + i, len - i < 64 ? len - i : 64, CFG[ni][0], CFG[ni][1]);
    for (int v = 0; v < 3; ++v) {
        memset(got, 0xA5, sizeof got);
        if (mfns[ni][v](t, c, len, got) != ws || memcmp(got, want, (len + 63) / 64 * 8))
            printf("FAIL masks n %d rules %d variant %d len %zu\n", CFG[ni][0], CFG[ni][1], v, len), exit(1);
    }
    ++cases;
}

static void verify_masks(void) {
    size_t u;
    uint8_t *t = guarded(8192, &u), *c = guarded(8192, &u);
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, 0xC0};
    for (int ni = 0; ni < (int)COUNT(CFG); ++ni)
        for (int kind = 0; kind < 4 + (int)COUNT(fills); ++kind) {
            fill(t, c, u, kind < 4 ? kind : 3, CFG[ni][0]);
            if (kind >= 4) memset(t, fills[kind - 4], u);
            for (size_t n = 0; n <= 300; ++n)
                for (size_t a = 0; a < 64; ++a)
                    expect_masks(t + a, c + a, n, ni), expect_masks(t + u - n - a, c + u - n - a, n, ni);
            for (size_t n = 4031; n <= 4161; ++n) expect_masks(t + u - n, c + u - n, n, ni);
        }
    printf("PASS: boundaries match scalar reference on %llu guarded cases\n", cases);
}

/* ---- (b) lookups under register pressure ---- */

/* Table of `segs` 64 B rows (segs/2 pairs of 128 B); pick the pair by `page`, depth first. */
AI __m512i tree(const __m512i *seg, const uint8_t *tab, __m512i idx, __m512i page, const int pairs,
                const int first, const int bit, const int reload) {
    if (pairs == 1) {
        __m512i lo = reload ? _mm512_load_si512(tab + 128 * first) : seg[2 * first];
        __m512i hi = reload ? _mm512_load_si512(tab + 128 * first + 64) : seg[2 * first + 1];
        return _mm512_permutex2var_epi8(lo, idx, hi);
    }
    __m512i a = tree(seg, tab, idx, page, pairs / 2, first, bit - 1, reload);
    __m512i b = tree(seg, tab, idx, page, pairs / 2, first + pairs / 2, bit - 1, reload);
    return _mm512_mask_blend_epi8(_mm512_test_epi8_mask(page, _mm512_set1_epi8(1 << bit)), a, b);
}

/* r[i] = tab[128 * page[i] + (idx[i] & 127)], page[i] < segs/2. `live` vectors stay live across
 * iterations and each takes one add per block; their sum is folded into the return value. */
AI uint64_t lookup(const uint8_t *tab, const uint8_t *in, const uint8_t *pg, size_t n, uint8_t *out,
                   const int segs, const int live, const int reload) {
    __m512i seg[32], acc[32], sum = _mm512_setzero_si512();
    if (!reload)
#pragma GCC unroll 32
        for (int s = 0; s < segs; ++s) seg[s] = _mm512_load_si512(tab + 64 * s);
#pragma GCC unroll 32
    for (int j = 0; j < live; ++j) acc[j] = _mm512_set1_epi8(j);
    for (size_t i = 0; i < n; i += 64) {
        uint64_t m = n - i >= 64 ? ~0ULL : ~0ULL >> (64 - (n - i));
        __m512i idx = _mm512_maskz_loadu_epi8(m, in + i), page = _mm512_maskz_loadu_epi8(m, pg + i);
        const uint8_t *t = tab;
        if (reload) __asm__ volatile("" : "+r"(t)); /* stop the table loads being hoisted */
        __m512i r = tree(seg, t, idx, page, segs / 2, 0, __builtin_ctz(segs / 2) - 1, reload);
        _mm512_mask_storeu_epi8(out + i, m, r);
        r = _mm512_maskz_mov_epi8(m, r);
#pragma GCC unroll 32
        for (int j = 0; j < live; ++j) acc[j] = _mm512_add_epi8(acc[j], r);
    }
#pragma GCC unroll 32
    for (int j = 0; j < live; ++j) sum = _mm512_xor_si512(sum, _mm512_add_epi8(acc[j], _mm512_set1_epi8(j * 7)));
    return _mm512_reduce_add_epi64(sum);
}

typedef uint64_t (*lfn)(const uint8_t *, const uint8_t *, const uint8_t *, size_t, uint8_t *);
#define LV(s, l)                                                                                   \
    NI uint64_t hoist##s##_##l(const uint8_t *t, const uint8_t *i, const uint8_t *p, size_t n, uint8_t *o) { \
        return lookup(t, i, p, n, o, s, l, 0);                                                     \
    }                                                                                              \
    NI uint64_t reload##s##_##l(const uint8_t *t, const uint8_t *i, const uint8_t *p, size_t n, uint8_t *o) { \
        return lookup(t, i, p, n, o, s, l, 1);                                                     \
    }
#define LS(s) LV(s, 0) LV(s, 8) LV(s, 16) LV(s, 24) LV(s, 32)
LS(8)
LS(16)
LS(32)
#define LP(s, l) {hoist##s##_##l, reload##s##_##l}
#define LR(s) {LP(s, 0), LP(s, 8), LP(s, 16), LP(s, 24), LP(s, 32)}
static const lfn lfns[3][5][2] = {LR(8), LR(16), LR(32)};
static const int SEGS[] = {8, 16, 32}, LIVE[] = {0, 8, 16, 24, 32};

static uint64_t scalar_lookup(const uint8_t *tab, const uint8_t *in, const uint8_t *pg, size_t n,
                              uint8_t *out, int live) {
    uint8_t total[64] = {0};
    for (size_t i = 0; i < n; ++i) out[i] = tab[128 * pg[i] + (in[i] & 127)], total[i % 64] += out[i];
    uint8_t s[64] = {0};
    for (int j = 0; j < live; ++j)
        for (int k = 0; k < 64; ++k) s[k] ^= (uint8_t)(j + total[k] + j * 7);
    uint64_t q[8], r = 0;
    memcpy(q, s, 64);
    for (int k = 0; k < 8; ++k) r += q[k];
    return r;
}

static void verify_lookups(uint8_t *tab) {
    size_t u;
    uint8_t *in = guarded(8192, &u), *pg = guarded(8192, &u), *out = guarded(8192, &u);
    static uint8_t want[8192];
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, -1};
    cases = 0;
    for (int si = 0; si < 3; ++si)
        for (int li = 0; li < 5; ++li)
            for (size_t f = 0; f < COUNT(fills); ++f) {
                for (size_t i = 0; i < u; ++i)
                    in[i] = fills[f] < 0 ? (int)(rnd() & 255) : fills[f], pg[i] = rnd() % (SEGS[si] / 2);
                for (size_t n = 0; n <= 4161; n = n == 200 ? 4031 : n + 1)
                    for (size_t a = 0; a < (n <= 200 ? 64 : 2); ++a) {
                        size_t at = n & 1 ? a : u - n - a;
                        uint64_t w = scalar_lookup(tab, in + at, pg + at, n, want, LIVE[li]);
                        for (int v = 0; v < 2; ++v) {
                            uint8_t *o = out + u - n - a;
                            if (lfns[si][li][v](tab, in + at, pg + at, n, o) != w || memcmp(o, want, n))
                                printf("FAIL lookup segs %d live %d variant %d len %zu\n", SEGS[si], LIVE[li],
                                       v, n), exit(1);
                        }
                        ++cases;
                    }
            }
    printf("PASS: lookups match scalar reference on %llu guarded cases\n", cases);
}

/* ---- timing ---- */

static void peaks(const uint8_t *tab) {
    enum { LEN = 8192 };
    size_t u;
    uint8_t *t = guarded(LEN, &u), *c = guarded(LEN, &u), *out = guarded(LEN, &u);
    for (int ni = 0; ni < (int)COUNT(CFG); ++ni)
        for (int kind = 0; kind < 4; ++kind) {
            fill(t, c, LEN, kind, CFG[ni][0]);
            double best[3] = {0};
            for (int r = 0; r < 15; ++r)
                for (int v = 0; v < 3; ++v) {
                    uint64_t s = 0;
                    double t0 = now_ns();
                    for (int i = 0; i < 1000; ++i) {
                        const uint8_t *p = t;
                        __asm__ volatile("" : "+r"(p));
                        s += mfns[ni][v](p, c, LEN, (uint64_t *)out);
                    }
                    double rate = 1000.0 * LEN / (now_ns() - t0);
                    __asm__ volatile("" : : "r"(s));
                    if (rate > best[v]) best[v] = rate;
                }
            printf("masks %2d %2d %5s %7.2f %7.2f %7.2f\n", CFG[ni][0], CFG[ni][1], DENS[kind], best[0],
                   best[1], best[2]);
        }
    uint8_t *pg = c;
    for (int si = 0; si < 3; ++si) {
        for (int i = 0; i < LEN; ++i) t[i] = rnd(), pg[i] = rnd() % (SEGS[si] / 2);
        for (int li = 0; li < 5; ++li) {
            double best[2] = {0};
            for (int r = 0; r < 15; ++r)
                for (int v = 0; v < 2; ++v) {
                    uint64_t s = 0;
                    double t0 = now_ns();
                    for (int i = 0; i < 300; ++i) s += lfns[si][li][v](tab, t, pg, LEN, out);
                    double rate = 300.0 * LEN / (now_ns() - t0);
                    __asm__ volatile("" : : "r"(s));
                    if (rate > best[v]) best[v] = rate;
                }
            printf("lookup %2d %2d %7.2f %7.2f\n", SEGS[si], LIVE[li], best[0], best[1]);
        }
    }
    fflush(stdout);
}

/* Best ns per call over buffers covering `set` bytes, visited in shuffled order. `what` 0 times the
 * three mask variants at 19 classes, 1 the two lookup variants at 2 KB with 16 live vectors. */
static void run(int what, const uint8_t *data, const uint8_t *cls, const uint8_t *tab, size_t set,
                size_t len, int mixed) {
    size_t stride = ((mixed ? 256 : len) + 127) / 64 * 64;
    if (stride > set) return;
    size_t cnt = set / stride, min = (1 << 21) / stride + 64;
    uint32_t *order = malloc((cnt + min) * sizeof *order), *lens = malloc(cnt * sizeof *lens);
    size_t m = visit_order(order, cnt, min);
    for (size_t i = 0; i < cnt; ++i) lens[i] = mixed ? rnd() % 257 : len;
    static uint8_t out[(1 << 20) + 128];
    int nv = what ? 2 : 3;
    double best[3] = {1e18, 1e18, 1e18};
    for (int r = 0; r < 5; ++r)
        for (int v = 0; v < nv; ++v) {
            uint64_t s = 0;
            double t0 = now_ns();
            for (size_t i = 0; i < m; ++i) {
                size_t at = order[i] * stride, n = lens[order[i]];
                s += what ? lfns[2][2][v](tab, data + at, cls + at, n, out)
                          : mfns[6][v](data + at, cls + at, n, (uint64_t *)out);
            }
            double ns = (now_ns() - t0) / m;
            __asm__ volatile("" : : "r"(s));
            if (ns < best[v]) best[v] = ns;
        }
    char l[24] = "mixed";
    if (!mixed) snprintf(l, sizeof l, "%zu", len);
    printf("%s %7s %7zu", what ? "lsum" : "msum", l, set >> 10);
    for (int v = 0; v < nv; ++v) printf(" %10.2f", best[v]);
    putchar('\n');
    fflush(stdout);
    free(order), free(lens);
}

int main(void) {
    static uint8_t tab[2048] __attribute__((aligned(64)));
    for (size_t i = 0; i < sizeof tab; ++i) tab[i] = rnd();
    verify_masks();
    verify_lookups(tab);
    puts("masks n density pext compress bytes (GB/s); lookup rows(64B) live hoist reload (GB/s)");
    peaks(tab);
    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1];
    uint8_t *data = guarded(max + 64, NULL), *cls = guarded(max + 64, NULL);
    puts("msum/lsum len set_KB: ns/call (msum: pext compress bytes; lsum: hoist reload)");
    for (int what = 0; what < 2; ++what) {
        if (what == 0) fill(data, cls, max, 3, 19);
        else
            for (size_t i = 0; i < max; ++i) cls[i] = rnd() % 16;
        for (size_t li = 0; li <= COUNT(BENCH_LENS); ++li)
            for (size_t si = 0; si < COUNT(BENCH_SETS); ++si)
                run(what, data, cls, tab, BENCH_SETS[si], li < COUNT(BENCH_LENS) ? BENCH_LENS[li] : 0,
                    li == COUNT(BENCH_LENS));
    }
    return 0;
}
