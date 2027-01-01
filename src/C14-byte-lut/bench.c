/* C14: out[i] = tab[in[i]] for 16/64/128/256-entry byte tables, from registers vs from memory. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define AI static inline __attribute__((always_inline))

/* reg: one shuffle (256: two vpermi2b + mask); split: the same table as 64-entry vpermb pieces;
 * gather: 4x vpgatherdd; scalar: byte loads, 8 per step. */
enum { REG, SPLIT, GATHER, SCALAR, NV };

/* What each register form computes for an index outside its table. */
AI uint8_t reference(const uint8_t *tab, uint8_t x, const int size) {
    return size == 16 ? (x & 0x80 ? 0 : tab[x & 15]) : tab[x & (size - 1)];
}

typedef struct {
    __m512i t0, t1, t2, t3;
} regs_t;

AI __m512i lookup_reg(regs_t r, __m512i x, const int size, const int how) {
    if (size == 16) return _mm512_shuffle_epi8(r.t0, x);
    if (size == 64) return _mm512_permutexvar_epi8(x, r.t0);
    if (size == 128) {
        if (how == REG) return _mm512_permutex2var_epi8(r.t0, x, r.t1);
        return _mm512_mask_mov_epi8(_mm512_permutexvar_epi8(x, r.t0), _mm512_test_epi8_mask(x, _mm512_set1_epi8(0x40)),
                                    _mm512_permutexvar_epi8(x, r.t1));
    }
    if (how == REG)
        return _mm512_mask_mov_epi8(_mm512_permutex2var_epi8(r.t0, x, r.t1), _mm512_movepi8_mask(x),
                                    _mm512_permutex2var_epi8(r.t2, x, r.t3));
    __mmask64 b6 = _mm512_test_epi8_mask(x, _mm512_set1_epi8(0x40)), b7 = _mm512_movepi8_mask(x);
    __m512i lo = _mm512_mask_mov_epi8(_mm512_permutexvar_epi8(x, r.t0), b6, _mm512_permutexvar_epi8(x, r.t1));
    __m512i hi = _mm512_mask_mov_epi8(_mm512_permutexvar_epi8(x, r.t2), b6, _mm512_permutexvar_epi8(x, r.t3));
    return _mm512_mask_mov_epi8(lo, b7, hi);
}

/* `tab` has 3 readable bytes past `size`. */
AI __m512i lookup_gather(const uint8_t *tab, __m512i x, const int size) {
    __m512i idx = _mm512_and_si512(x, _mm512_set1_epi8((char)(size == 16 ? 15 : size - 1)));
    __m128i part[4] = {_mm512_castsi512_si128(idx), _mm512_extracti32x4_epi32(idx, 1),
                       _mm512_extracti32x4_epi32(idx, 2), _mm512_extracti32x4_epi32(idx, 3)};
#pragma GCC unroll 4
    for (int q = 0; q < 4; ++q)
        part[q] = _mm512_cvtepi32_epi8(_mm512_i32gather_epi32(_mm512_cvtepu8_epi32(part[q]), tab, 1));
    __m512i v = _mm512_inserti32x4(_mm512_castsi128_si512(part[0]), part[1], 1);
    v = _mm512_inserti32x4(_mm512_inserti32x4(v, part[2], 2), part[3], 3);
    return size == 16 ? _mm512_maskz_mov_epi8(~_mm512_movepi8_mask(x), v) : v;
}

AI void map(const uint8_t *tab, const uint8_t *in, uint8_t *out, size_t n, const int size, const int how) {
    if (how == SCALAR) {
        size_t i = 0;
        for (; i + 8 <= n; i += 8) {
#pragma GCC unroll 8
            for (int j = 0; j < 8; ++j) out[i + j] = reference(tab, in[i + j], size);
            __asm__ volatile("" ::: "memory"); /* keeps the loop scalar */
        }
        for (; i < n; ++i) {
            out[i] = reference(tab, in[i], size);
            __asm__ volatile("" ::: "memory");
        }
        return;
    }
    regs_t r = {0};
    if (how != GATHER) {
        if (size == 16) r.t0 = _mm512_broadcast_i32x4(_mm_loadu_si128((const __m128i *)tab));
        if (size >= 64) r.t0 = _mm512_loadu_si512(tab);
        if (size >= 128) r.t1 = _mm512_loadu_si512(tab + 64);
        if (size >= 256) r.t2 = _mm512_loadu_si512(tab + 128), r.t3 = _mm512_loadu_si512(tab + 192);
    }
    size_t i = 0;
    for (; i + 64 <= n; i += 64) {
        __m512i x = _mm512_loadu_si512(in + i);
        _mm512_storeu_si512(out + i, how == GATHER ? lookup_gather(tab, x, size) : lookup_reg(r, x, size, how));
    }
    if (i < n) {
        __mmask64 m = ~0ULL >> (64 - (n - i));
        __m512i x = _mm512_maskz_loadu_epi8(m, in + i);
        _mm512_mask_storeu_epi8(out + i, m, how == GATHER ? lookup_gather(tab, x, size) : lookup_reg(r, x, size, how));
    }
}

typedef void (*fn)(const uint8_t *, const uint8_t *, uint8_t *, size_t);
#define V(size, name, how)                                                                         \
    NI void name##size(const uint8_t *t, const uint8_t *i, uint8_t *o, size_t n) { map(t, i, o, n, size, how); }
#define VS(size) V(size, reg, REG) V(size, split, SPLIT) V(size, gather, GATHER) V(size, scalar, SCALAR)
VS(16) VS(64) VS(128) VS(256)
#define ROW(s) {reg##s, split##s, gather##s, scalar##s}
static const fn fns[4][NV] = {ROW(16), ROW(64), ROW(128), ROW(256)};
static const int SIZES[] = {16, 64, 128, 256};

static unsigned long long cases;

static void expect(const uint8_t *tab, const uint8_t *in, uint8_t *out, size_t n, int si) {
    for (int v = 0; v < NV; ++v) {
        memset(out, 0xA5, n);
        fns[si][v](tab, in, out, n);
        for (size_t i = 0; i < n; ++i)
            if (out[i] != reference(tab, in[i], SIZES[si]))
                printf("FAIL size %d variant %d len %zu at %zu\n", SIZES[si], v, n, i), exit(1);
    }
    ++cases;
}

static void verify(void) {
    size_t page, u;
    uint8_t *tabs = guarded(4096, &page), *in = guarded(8192, &u), *out = guarded(8192, &u);
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, -1};
    for (int si = 0; si < 4; ++si) {
        /* Table ends 3 bytes before a guard page: the slack the byte gather needs. */
        uint8_t *tab = tabs + page - SIZES[si] - 3;
        for (int i = 0; i < SIZES[si] + 3; ++i) tab[i] = rnd();
        for (size_t f = 0; f < COUNT(fills); ++f) {
            for (size_t i = 0; i < u; ++i) in[i] = fills[f] < 0 ? (int)(rnd() & 255) : fills[f];
            for (size_t n = 0; n <= 300; ++n)
                for (size_t a = 0; a < 64; ++a) {
                    expect(tab, in + a, out + u - n - a, n, si);
                    expect(tab, in + u - n - a, out + a, n, si);
                }
        }
        for (size_t i = 0; i < u; ++i) in[i] = i; /* every byte value in every lane */
        for (size_t n = 4031; n <= 4161; ++n) expect(tab, in + u - n, out + u - n, n, si);
    }
    printf("PASS: all variants match the scalar reference on %llu guarded cases\n", cases);
}

/* ns per call over a working set split into slots of input + output. "mix" lengths are 0-256. */
static void measure(const uint8_t *tab, int si, const char *kind, size_t len, size_t set) {
    int mix = kind[0] == 'm';
    size_t cap = mix ? 256 : len, slot = (2 * cap + 63) / 64 * 64;
    if (!slot) slot = 64;
    size_t slots = set / slot ? set / slot : 1;
    uint8_t *data = aligned_alloc(64, slots * slot);
    for (size_t i = 0; i < slots * slot; ++i) data[i] = rnd() & (SIZES[si] - 1);
    uint32_t *order = malloc((slots + 4096) * 2 * sizeof *order);
    size_t m = visit_order(order, slots, 4096);
    static uint16_t mixed[4096];
    for (int i = 0; i < 4096; ++i) mixed[i] = rnd() % 257;
    size_t reps = (1 << 21) / (m * (len ? len : 64));
    if (reps < 1) reps = 1;
    double best[NV] = {1e30, 1e30, 1e30, 1e30};
    for (int round = 0; round < 7; ++round)
        for (int v = 0; v < NV; ++v) {
            double t0 = now_ns();
            for (size_t r = 0; r < reps; ++r)
                for (size_t i = 0; i < m; ++i) {
                    uint8_t *p = data + order[i] * slot;
                    fns[si][v](tab, p, p + cap, mix ? mixed[i & 4095] : len);
                }
            double ns = (now_ns() - t0) / (reps * m);
            if (ns < best[v]) best[v] = ns;
        }
    printf("%s %3d %8zu %9zu %10.2f %10.2f %10.2f %10.2f\n", kind, SIZES[si], len, set >> 10, best[REG], best[SPLIT],
           best[GATHER], best[SCALAR]);
    free(order), free(data);
}

int main(void) {
    verify();
    static uint8_t tab[320] __attribute__((aligned(64)));
    for (int i = 0; i < 320; ++i) tab[i] = rnd();
    puts("kind size  len  set_KB  reg  split  gather  scalar  (ns/call)");
    for (int si = 0; si < 4; ++si) {
        for (size_t s = 0; s < COUNT(BENCH_SETS); ++s) measure(tab, si, "set", 4096, BENCH_SETS[s]);
        for (size_t l = 0; l < COUNT(BENCH_LENS); ++l)
            measure(tab, si, "len", BENCH_LENS[l], BENCH_LENS[l] >= (8 << 10) ? 2 * BENCH_LENS[l] : 16 << 10);
        measure(tab, si, "mix", 0, 16 << 10);
        measure(tab, si, "mix", 0, 256 << 20);
    }
    return 0;
}
