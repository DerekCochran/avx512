/* C04: splitting array-of-structs into per-field arrays: scalar, load + permute, or gather. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define AI static inline __attribute__((always_inline))
#define SCALAR_ONLY __attribute__((noinline, optimize("no-tree-vectorize")))

/* perm32[w][f][k]: merge source k (k = 1..w-1) into field f of 16 structs of w u32 fields. */
static uint32_t perm32[17][16][16][16];
static uint8_t perm8[3][2][64]; /* RGB: [channel][step][lane] */

static void init_tables(void) {
    for (int w = 2; w <= 16; ++w)
        for (int f = 0; f < w; ++f)
            for (int k = 1; k < w; ++k)
                for (int j = 0; j < 16; ++j) {
                    int at = f + j * w; /* source element of lane j */
                    int keep = k == 1 && at < 16 ? at : j;
                    perm32[w][f][k][j] = at >= 16 * k && at < 16 * (k + 1) ? 16 + at - 16 * k : keep;
                }
    for (int c = 0; c < 3; ++c)
        for (int j = 0; j < 64; ++j) {
            int at = c + 3 * j;
            perm8[c][0][j] = at < 128 ? at : 0;
            perm8[c][1][j] = at < 128 ? j : 64 + at - 128;
        }
}

/* Reference: `w` fields of `size` bytes per struct, extracting the first `nf`. */
SCALAR_ONLY static void reference(const uint8_t *src, uint8_t *const *out, size_t n, int w, int nf, int size) {
    for (size_t i = 0; i < n; ++i)
        for (int f = 0; f < nf; ++f) memcpy(out[f] + size * i, src + size * (i * w + f), size);
}

AI void scalar(const uint8_t *src, uint8_t *const *out, size_t n, const int w, const int nf) {
    for (size_t i = 0; i < n; ++i)
#pragma GCC unroll 4
        for (int f = 0; f < nf; ++f) {
            uint32_t v;
            memcpy(&v, src + 4 * (i * w + f), 4);
            memcpy(out[f] + 4 * i, &v, 4);
        }
}

AI void perm_block(const uint8_t *src, uint8_t *const *out, size_t i, const int w, const int nf,
                   const __m512i *idx, unsigned rem, const int tail) {
    __m512i r[16];
    size_t elems = (size_t)rem * w;
#pragma GCC unroll 16
    for (int k = 0; k < w; ++k) {
        const uint8_t *p = src + 4 * (i * w + 16 * k);
        size_t left = elems > 16u * k ? elems - 16u * k : 0;
        r[k] = tail ? _mm512_maskz_loadu_epi32(_bzhi_u32(0xFFFF, left), p) : _mm512_loadu_si512(p);
    }
#pragma GCC unroll 4
    for (int f = 0; f < nf; ++f) {
        __m512i v = r[0];
#pragma GCC unroll 16
        for (int k = 1; k < w; ++k) v = _mm512_permutex2var_epi32(v, idx[f * w + k], r[k]);
        if (tail) _mm512_mask_storeu_epi32(out[f] + 4 * i, _bzhi_u32(0xFFFF, rem), v);
        else _mm512_storeu_si512(out[f] + 4 * i, v);
    }
}

AI void perm(const uint8_t *src, uint8_t *const *out, size_t n, const int w, const int nf) {
    __m512i idx[64];
#pragma GCC unroll 4
    for (int f = 0; f < nf; ++f)
#pragma GCC unroll 16
        for (int k = 1; k < w; ++k) idx[f * w + k] = _mm512_loadu_si512(perm32[w][f][k]);
    size_t i = 0;
    for (; i + 16 <= n; i += 16) perm_block(src, out, i, w, nf, idx, 16, 0);
    if (i < n) perm_block(src, out, i, w, nf, idx, n - i, 1);
}

AI void gather(const uint8_t *src, uint8_t *const *out, size_t n, const int w, const int nf) {
    const __m512i at = _mm512_mullo_epi32(_mm512_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15),
                                          _mm512_set1_epi32(w));
    size_t i = 0;
    for (; i + 16 <= n; i += 16)
#pragma GCC unroll 4
        for (int f = 0; f < nf; ++f)
            _mm512_storeu_si512(out[f] + 4 * i, _mm512_i32gather_epi32(at, src + 4 * (i * w + f), 4));
    if (i < n) {
        __mmask16 m = _bzhi_u32(0xFFFF, n - i);
#pragma GCC unroll 4
        for (int f = 0; f < nf; ++f) {
            __m512i v = _mm512_mask_i32gather_epi32(_mm512_setzero_si512(), m, at, src + 4 * (i * w + f), 4);
            _mm512_mask_storeu_epi32(out[f] + 4 * i, m, v);
        }
    }
}

/* RGB bytes. */
SCALAR_ONLY static void rgb_scalar(const uint8_t *src, uint8_t *const *out, size_t n) {
    for (size_t i = 0; i < n; ++i)
        for (int c = 0; c < 3; ++c) out[c][i] = src[3 * i + c];
}

NI void rgb_perm(const uint8_t *src, uint8_t *const *out, size_t n) {
    __m512i idx[3][2];
#pragma GCC unroll 3
    for (int c = 0; c < 3; ++c)
        idx[c][0] = _mm512_loadu_si512(perm8[c][0]), idx[c][1] = _mm512_loadu_si512(perm8[c][1]);
    for (size_t i = 0; i < n; i += 64) {
        size_t rem = n - i;
        __m512i r[3];
        __mmask64 keep = ~0ULL;
        if (rem >= 64) {
#pragma GCC unroll 3
            for (int k = 0; k < 3; ++k) r[k] = _mm512_loadu_si512(src + 3 * i + 64 * k);
        } else {
            keep = _bzhi_u64(~0ULL, rem);
#pragma GCC unroll 3
            for (int k = 0; k < 3; ++k) {
                size_t left = 3 * rem > 64u * k ? 3 * rem - 64u * k : 0;
                r[k] = _mm512_maskz_loadu_epi8(_bzhi_u64(~0ULL, left > 64 ? 64 : left), src + 3 * i + 64 * k);
            }
        }
#pragma GCC unroll 3
        for (int c = 0; c < 3; ++c) {
            __m512i v = _mm512_permutex2var_epi8(r[0], idx[c][0], r[1]);
            v = _mm512_permutex2var_epi8(v, idx[c][1], r[2]);
            _mm512_mask_storeu_epi8(out[c] + i, keep, v);
        }
    }
}

/* Each dword gather reads one byte past its pixel, so at least one pixel is left to the scalar tail. */
NI void rgb_gather(const uint8_t *src, uint8_t *const *out, size_t n) {
    const __m512i at = _mm512_setr_epi32(0, 3, 6, 9, 12, 15, 18, 21, 24, 27, 30, 33, 36, 39, 42, 45);
    size_t i = 0;
    for (; i + 16 < n; i += 16) {
        __m512i v = _mm512_i32gather_epi32(at, src + 3 * i, 1);
        _mm_storeu_si128((void *)(out[0] + i), _mm512_cvtepi32_epi8(v));
        _mm_storeu_si128((void *)(out[1] + i), _mm512_cvtepi32_epi8(_mm512_srli_epi32(v, 8)));
        _mm_storeu_si128((void *)(out[2] + i), _mm512_cvtepi32_epi8(_mm512_srli_epi32(v, 16)));
    }
    for (; i < n; ++i)
        for (int c = 0; c < 3; ++c) out[c][i] = src[3 * i + c];
}

#define CONFIG(w, nf)                                                                             \
    SCALAR_ONLY static void scalar_##w##_##nf(const uint8_t *s, uint8_t *const *o, size_t n) {    \
        scalar(s, o, n, w, nf);                                                                   \
    }                                                                                             \
    NI void perm_##w##_##nf(const uint8_t *s, uint8_t *const *o, size_t n) { perm(s, o, n, w, nf); } \
    NI void gather_##w##_##nf(const uint8_t *s, uint8_t *const *o, size_t n) { gather(s, o, n, w, nf); }
CONFIG(2, 2)
CONFIG(3, 3)
CONFIG(4, 4)
CONFIG(2, 1)
CONFIG(4, 1)
CONFIG(8, 1)
CONFIG(16, 1)

typedef void (*fn)(const uint8_t *, uint8_t *const *, size_t);
#define ROW(name, w, nf) {name, w, nf, 4, {scalar_##w##_##nf, perm_##w##_##nf, gather_##w##_##nf}}
static const struct config {
    const char *name;
    int w, nf, size; /* fields per struct, fields extracted, bytes per field */
    fn f[3];
} configs[] = {
    ROW("all2", 2, 2), ROW("all3", 3, 3), ROW("all4", 4, 4),
    {"rgb", 3, 3, 1, {rgb_scalar, rgb_perm, rgb_gather}},
    ROW("one2", 2, 1), ROW("one4", 4, 1), ROW("one8", 8, 1), ROW("one16", 16, 1),
};
static const char *variants[] = {"scalar", "perm", "gather"};

static unsigned long long cases;

/* Runs every variant on `src` and compares with the reference; outputs end at a guard page. */
static void expect(const struct config *c, const uint8_t *src, size_t n, uint8_t *const *end, uint8_t *const *ref) {
    uint8_t *out[4];
    size_t bytes = n * c->size;
    reference(src, ref, n, c->w, c->nf, c->size);
    for (int v = 0; v < 3; ++v) {
        for (int f = 0; f < c->nf; ++f) {
            out[f] = end[f] - bytes;
            memset(out[f], 0xA5, bytes);
        }
        c->f[v](src, out, n);
        for (int f = 0; f < c->nf; ++f)
            if (memcmp(out[f], ref[f], bytes))
                printf("FAIL %s %s n %zu align %zu\n", c->name, variants[v], n, (size_t)src & 63), exit(1);
    }
    ++cases;
}

static void verify(void) {
    size_t usable, out_usable;
    uint8_t *b = guarded(8 << 20, &usable), *end = b + usable, *oend[4], *ref[4];
    for (int f = 0; f < 4; ++f) {
        oend[f] = guarded(1 << 20, &out_usable) + out_usable;
        ref[f] = malloc(1 << 20);
    }
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, -1};
    static const size_t big[] = {1024, 4096, 65536};
    for (size_t x = 0; x < COUNT(fills); ++x) {
        for (size_t i = 0; i < usable; ++i) b[i] = fills[x] < 0 ? (int)(rnd() & 255) : fills[x];
        for (size_t c = 0; c < COUNT(configs); ++c) {
            const struct config *k = &configs[c];
            size_t unit = (size_t)k->w * k->size;
            for (size_t n = 0; n <= 200; ++n)
                for (size_t a = 0; a < 64; ++a)
                    expect(k, b + a, n, oend, ref), expect(k, end - n * unit - a, n, oend, ref);
            for (size_t s = 0; s < COUNT(big); ++s)
                for (size_t n = big[s] - 17; n <= big[s] + 17; ++n)
                    expect(k, b + (n & 63), n, oend, ref), expect(k, end - n * unit, n, oend, ref);
        }
    }
    printf("PASS: split fields match scalar reference on %llu guarded cases\n", cases);
}

static int counter_open(uint32_t type, uint64_t config) {
    struct perf_event_attr a = {.type = type, .size = sizeof a, .config = config,
                                .exclude_kernel = 1, .exclude_hv = 1};
    return syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
}

/* Per 64 B instruction, all addresses in L1: a ZMM load, a 16-lane gather of consecutive
 * elements, and a gather of the same element 16 times. */
#define PROBE(name, body)                                                                          \
    NI void name(const uint32_t *p, const uint32_t *idx, size_t iters) {                           \
        __asm__ volatile("vmovdqu32 (%2), %%zmm1\n\t" ".p2align 6\n1:\n\t" body body body body     \
                         "dec %0\n\t" "jnz 1b\n\t" "vzeroupper"                                    \
                         : "+r"(iters) : "r"(p), "r"(idx) : "xmm1", "xmm2", "k1", "cc", "memory"); \
    }
PROBE(probe_load, "vmovdqu32 (%1), %%zmm2\n\t")
PROBE(probe_gather, "kxnorw %%k1, %%k1, %%k1\n\t" "vpxord %%zmm2, %%zmm2, %%zmm2\n\t"
                    "vpgatherdd (%1,%%zmm1,4), %%zmm2%{%%k1%}\n\t")

static void probes(void) {
    static uint32_t data[64] __attribute__((aligned(64))), seq[16], same[16];
    for (int i = 0; i < 16; ++i) seq[i] = i;
    /* cycles, then AMD raw events: retired macro-ops (0xC1) and load dispatches (0x29, umask 1). */
    int fd[3] = {counter_open(PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES),
                 counter_open(PERF_TYPE_RAW, 0xC1), counter_open(PERF_TYPE_RAW, 0x0129)};
    if (!__builtin_cpu_is("amd")) fd[1] = fd[2] = -1;
    struct { const char *name; void (*f)(const uint32_t *, const uint32_t *, size_t); const uint32_t *idx; } p[] = {
        {"load", probe_load, seq}, {"gather_seq", probe_gather, seq}, {"gather_same", probe_gather, same}};
    for (size_t i = 0; i < COUNT(p); ++i) {
        printf("probe %s", p[i].name);
        for (int e = 0; e < 3; ++e) {
            double best = 1e18;
            for (int r = 0; r < 5; ++r) {
                uint64_t c = counter_read(fd[e]);
                p[i].f(data, p[i].idx, 1000000);
                c = counter_read(fd[e]) - c;
                if (c / 4e6 < best) best = c / 4e6;
            }
            if (fd[e] < 0) printf(" -");
            else printf(" %.2f", best);
        }
        putchar('\n');
    }
}

static uint8_t *dst[4];

/* Best ns per call over inputs covering `set` bytes, visited in shuffled order. */
static void run(const struct config *c, const uint8_t *data, size_t set, size_t len, int mixed, size_t align) {
    size_t unit = (size_t)c->w * c->size;
    size_t stride = ((mixed ? 256 : len) * unit + 127) / 64 * 64;
    if (stride > set) return;
    size_t cnt = set / stride, min = (1 << 22) / stride + 64;
    uint32_t *order = malloc((cnt + min) * sizeof *order), *lens = malloc(cnt * sizeof *lens);
    size_t m = visit_order(order, cnt, min);
    for (size_t i = 0; i < cnt; ++i) lens[i] = mixed ? rnd() % 257 : len;
    double best[3] = {1e18, 1e18, 1e18};
    for (int r = 0; r < 3; ++r)
        for (int v = 0; v < 3; ++v) {
            double t0 = now_ns();
            for (size_t i = 0; i < m; ++i) c->f[v](data + order[i] * stride + align, dst, lens[order[i]]);
            double ns = (now_ns() - t0) / m;
            if (ns < best[v]) best[v] = ns;
        }
    char l[24] = "mixed";
    if (!mixed) snprintf(l, sizeof l, "%zu", len);
    printf("split %-5s %7s %2zu %7zu %10.2f %10.2f %10.2f\n", c->name, l, align, set >> 10, best[0], best[1], best[2]);
    fflush(stdout);
    free(order), free(lens);
}

/* 16 KB of input split repeatedly: input GB/s. */
static void peak(const struct config *c, const uint8_t *data, size_t align) {
    size_t unit = (size_t)c->w * c->size, n = 16384 / unit, calls = (64u << 20) / 16384;
    double best[3] = {0};
    for (int r = 0; r < 7; ++r)
        for (int v = 0; v < 3; ++v) {
            double t0 = now_ns();
            for (size_t i = 0; i < calls; ++i) c->f[v](data + align, dst, n);
            double rate = (double)calls * n * unit / (now_ns() - t0);
            if (rate > best[v]) best[v] = rate;
        }
    printf("peak  %-5s %7zu %2zu       - %10.1f %10.1f %10.1f\n", c->name, n, align, best[0], best[1], best[2]);
}

int main(void) {
    init_tables();
    verify();
    probes();
    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1];
    uint8_t *data = guarded(max + 64, NULL);
    for (size_t i = 0; i < max + 64; ++i) data[i] = rnd();
    for (int f = 0; f < 4; ++f) dst[f] = guarded(16 << 20, NULL), memset(dst[f], 0, 16 << 20);
    puts("kind  config    len al  set_KB     scalar       perm     gather  (split: ns/call; peak: GB/s)");
    static const size_t aligns[] = {0, 1};
    for (size_t c = 0; c < COUNT(configs); ++c)
        for (size_t a = 0; a < COUNT(aligns); ++a) peak(&configs[c], data, aligns[a]);
    for (size_t c = 0; c < COUNT(configs); ++c)
        for (size_t li = 0; li <= COUNT(BENCH_LENS); ++li)
            for (size_t a = 0; a < COUNT(aligns); ++a)
                for (size_t si = 0; si < COUNT(BENCH_SETS); ++si)
                    if (li < COUNT(BENCH_LENS)) run(&configs[c], data, BENCH_SETS[si], BENCH_LENS[li], 0, aligns[a]);
                    else run(&configs[c], data, BENCH_SETS[si], 0, 1, aligns[a]);
    return 0;
}
