/* C10: 16-lane table lookup inside a loop body that also does cross-lane shuffles. */
#include <immintrin.h>
#include "bench.h"

#define NI __attribute__((noinline))
#define AI static inline __attribute__((always_inline))
#define SCALAR_ONLY __attribute__((noinline, optimize("no-tree-vectorize")))

enum { NONE, GATHER, SET, STK, P16, P32, P64, P128, P256, MGATHER, CGE, LOOP, INS, KINDS };
static const char *names[] = {"none", "gather", "set", "stk", "perm16", "perm32", "perm64",
                              "perm128", "perm256", "mgather", "cge", "loop", "ins"};
enum { PAR, SER };
static const int SHUF[] = {0, 4, 16, 32, 64};
#define NS 5

static uint8_t ctl[4][64] __attribute__((aligned(64)));

typedef struct {
    const uint32_t *in;
    uint32_t *out;
    size_t n;               /* lanes */
    const void *table;      /* dword entries, or bytes followed by 3 readable bytes */
    uint32_t mask, seed;    /* mask = entries - 1 */
    const uint16_t *sel;    /* sparse kinds: one lane mask per 16 lanes */
} job;

/* 16 scalar loads; `ix` goes through memory so the compiler cannot use vpextrd. */
#define IDX_TO_STACK(idx)                          \
    uint32_t ix[16] __attribute__((aligned(64)));  \
    _mm512_store_si512(ix, idx);                   \
    __asm__ volatile("" : "+m"(ix))
#define T(j) (byte ? ((const uint8_t *)table)[ix[j]] : ((const uint32_t *)table)[ix[j]])

AI __m512i lookup(const int kind, const int byte, __m512i idx, __mmask16 m, const void *table, const __m512i *t) {
    const __m512i zero = _mm512_setzero_si512();
    switch (kind) {
    case NONE: return idx;
    case GATHER: case MGATHER: {
        __m512i v = byte ? _mm512_mask_i32gather_epi32(zero, m, idx, table, 1)
                         : _mm512_mask_i32gather_epi32(zero, m, idx, table, 4);
        return byte ? _mm512_and_si512(v, _mm512_set1_epi32(0xFF)) : v;
    }
    case SET: {
        IDX_TO_STACK(idx);
        return _mm512_setr_epi32(T(0), T(1), T(2), T(3), T(4), T(5), T(6), T(7),
                                 T(8), T(9), T(10), T(11), T(12), T(13), T(14), T(15));
    }
    case STK: { /* assemble through the stack: no vpinsrd, but the reload cannot be forwarded */
        IDX_TO_STACK(idx);
        uint32_t r[16] __attribute__((aligned(64)));
#pragma GCC unroll 16
        for (int j = 0; j < 16; ++j) r[j] = T(j);
        __asm__ volatile("" : "+m"(r));
        return _mm512_load_si512(r);
    }
    case CGE: {
        __m512i packed = _mm512_maskz_compress_epi32(m, idx);
        __mmask16 k = _bzhi_u32(0xFFFF, _mm_popcnt_u32(m));
        __m512i v = _mm512_mask_i32gather_epi32(zero, k, packed, table, 4);
        return _mm512_maskz_expand_epi32(m, v);
    }
    case LOOP: {
        IDX_TO_STACK(idx);
        uint32_t r[16] __attribute__((aligned(64))) = {0};
        for (unsigned b = m; b; b &= b - 1) r[__builtin_ctz(b)] = T(__builtin_ctz(b));
        __asm__ volatile("" : "+m"(r));
        return _mm512_load_si512(r);
    }
    case INS: { /* scalar loads merged into a register: nothing to reload */
        IDX_TO_STACK(idx);
        __m512i r = zero;
        for (unsigned b = m; b; b &= b - 1) r = _mm512_mask_set1_epi32(r, b & -b, T(__builtin_ctz(b)));
        return r;
    }
    case P16: return _mm512_permutexvar_epi32(idx, t[0]);
    case P32: return _mm512_permutex2var_epi32(t[0], idx, t[1]);
    default: {
        const int pairs = kind == P64 ? 2 : kind == P128 ? 4 : 8;
        __m512i r[8];
#pragma GCC unroll 8
        for (int p = 0; p < pairs; ++p) r[p] = _mm512_permutex2var_epi32(t[2 * p], idx, t[2 * p + 1]);
        /* merge neighbours on index bit 5, then 6, then 7 */
#pragma GCC unroll 3
        for (int s = 1; s < pairs; s *= 2) {
            __mmask16 hi = _mm512_test_epi32_mask(idx, _mm512_set1_epi32(32 * s));
#pragma GCC unroll 8
            for (int p = 0; p < pairs; p += 2 * s) r[p] = _mm512_mask_mov_epi32(r[p], hi, r[p + s]);
        }
        return r[0];
    }
    }
}

AI void body(const job *j, const int kind, const int shape, const int s, const int byte) {
    const uint32_t *in = j->in;
    uint32_t *out = j->out;
    const void *table = j->table;
    const uint16_t *sel = j->sel;
    const __m512i mask = _mm512_set1_epi32(j->mask);
    const __m512i step = _mm512_set1_epi32(0x9E3779B9);
    __m512i key = _mm512_set1_epi32(j->seed), p[4], t[16];
#pragma GCC unroll 4
    for (int c = 0; c < 4; ++c) p[c] = _mm512_load_si512(ctl[c]);
    if (kind >= P16 && kind <= P256) {
        const int regs = kind == P16 ? 1 : 2 << (kind - P32);
#pragma GCC unroll 16
        for (int r = 0; r < regs; ++r) t[r] = _mm512_loadu_si512((const uint32_t *)table + 16 * r);
    }
    for (size_t i = 0; i < j->n; i += 16) {
        size_t rem = j->n - i;
        __mmask16 live = rem >= 16 ? 0xFFFF : _bzhi_u32(0xFFFF, rem);
        __m512i v = rem >= 16 ? _mm512_loadu_si512(in + i) : _mm512_maskz_loadu_epi32(live, in + i);
        __mmask16 m = kind >= MGATHER || sel ? live & sel[i / 16] : live;
        __m512i res;
        if (shape == PAR) {
            __m512i c[4] = {v, v, v, v};
#pragma GCC unroll 64
            for (int q = 0; q < s; ++q) c[q & 3] = _mm512_permutexvar_epi8(p[q & 3], c[q & 3]);
            __m512i idx = _mm512_and_si512(_mm512_add_epi32(v, key), mask);
            __m512i r = lookup(kind, byte, idx, m, table, t);
            if (sel) r = _mm512_maskz_mov_epi32(m, r);
            res = _mm512_ternarylogic_epi32(c[0], c[1], c[2], 0x96);
            res = _mm512_ternarylogic_epi32(res, c[3], r, 0x96);
        } else {
            __m512i x = v;
#pragma GCC unroll 32
            for (int q = 0; q < s / 2; ++q) x = _mm512_permutexvar_epi8(p[0], x);
            __m512i idx = _mm512_and_si512(_mm512_add_epi32(x, key), mask);
            res = lookup(kind, byte, idx, m, table, t);
            /* scalar loads also fill unwanted lanes, which the shuffles below would spread */
            if (kind != NONE && (sel || rem < 16)) res = _mm512_maskz_mov_epi32(m, res);
#pragma GCC unroll 32
            for (int q = 0; q < s / 2; ++q) res = _mm512_permutexvar_epi8(p[1], res);
        }
        if (rem >= 16) _mm512_storeu_si512(out + i, res);
        else _mm512_mask_storeu_epi32(out + i, live, res);
        key = _mm512_add_epi32(key, step);
    }
}

typedef void (*fn)(const job *);
/* fns[byte][kind][shape][shuffle index] */
static fn fns[2][KINDS][2][NS];

#define F(k, sh, s, b) \
    NI static void f_##k##_##sh##_##s##_##b(const job *j) { body(j, k, sh, s, b); }
#define REG(k, sh, s, si, b) fns[b][k][sh][si] = f_##k##_##sh##_##s##_##b;
#define EACH_S(X, k, sh, b) X(k, sh, 0, 0, b) X(k, sh, 4, 1, b) X(k, sh, 16, 2, b) X(k, sh, 32, 3, b) X(k, sh, 64, 4, b)
#define DEF(k, sh, s, si, b) F(k, sh, s, b)
#define EACH(X, k, b) EACH_S(X, k, PAR, b) EACH_S(X, k, SER, b)
#define DWORD_KINDS(X) \
    EACH(X, NONE, 0) EACH(X, GATHER, 0) EACH(X, SET, 0) EACH(X, STK, 0) EACH(X, P16, 0) EACH(X, P32, 0) \
    EACH(X, P64, 0) EACH(X, P128, 0) EACH(X, P256, 0) EACH(X, MGATHER, 0) EACH(X, CGE, 0) EACH(X, LOOP, 0) EACH(X, INS, 0)
#define BYTE_KINDS(X) EACH(X, GATHER, 1) EACH(X, SET, 1)
DWORD_KINDS(DEF)
BYTE_KINDS(DEF)
static void init_fns(void) {
    DWORD_KINDS(REG)
    BYTE_KINDS(REG)
}

/* Scalar model of body(). */
SCALAR_ONLY static void reference(const job *j, int kind, int shape, int s, int byte) {
    uint32_t key = j->seed;
    for (size_t i = 0; i < j->n; i += 16, key += 0x9E3779B9u) {
        size_t live = j->n - i < 16 ? j->n - i : 16;
        uint8_t v[64] = {0}, c[4][64], t[64];
        uint32_t w[16], r[16] = {0}, res[16];
        memcpy(v, j->in + i, 4 * live);
        for (int q = 0; q < 4; ++q) memcpy(c[q], v, 64);
        for (int q = 0; q < (shape == PAR ? s : s / 2); ++q) {
            int d = shape == PAR ? q & 3 : 0;
            for (int b = 0; b < 64; ++b) t[b] = c[d][ctl[d][b] & 63];
            memcpy(c[d], t, 64);
        }
        memcpy(w, shape == PAR ? v : c[0], 64);
        for (size_t l = 0; l < 16; ++l) {
            uint32_t idx = (w[l] + key) & j->mask;
            int on = l < live && (!j->sel || (j->sel[i / 16] >> l & 1));
            if (kind == NONE) r[l] = idx;
            else if (on) r[l] = byte ? ((const uint8_t *)j->table)[idx] : ((const uint32_t *)j->table)[idx];
        }
        if (shape == PAR) {
            uint8_t x[64];
            for (int b = 0; b < 64; ++b) x[b] = c[0][b] ^ c[1][b] ^ c[2][b] ^ c[3][b];
            memcpy(res, x, 64);
            for (int l = 0; l < 16; ++l) res[l] ^= r[l];
        } else {
            uint8_t x[64];
            memcpy(x, r, 64);
            for (int q = 0; q < s / 2; ++q) {
                for (int b = 0; b < 64; ++b) t[b] = x[ctl[1][b] & 63];
                memcpy(x, t, 64);
            }
            memcpy(res, x, 64);
        }
        memcpy(j->out + i, res, 4 * live);
    }
}

static unsigned long long cases;

static void expect(job *j, int byte, int kind, int shape, int si, uint32_t *oend) {
    static uint32_t ref[70000];
    j->out = ref;
    reference(j, kind, shape, SHUF[si], byte);
    j->out = oend - j->n;
    memset(j->out, 0xA5, 4 * j->n);
    fns[byte][kind][shape][si](j);
    if (memcmp(j->out, ref, 4 * j->n))
        printf("FAIL %s byte %d shape %d s %d n %zu entries %u\n", names[kind], byte, shape, SHUF[si], j->n, j->mask + 1), exit(1);
    ++cases;
}

static uint32_t perm_entries(int kind) { return 16u << (kind - P16); }

static void verify(void) {
    size_t usable, ou, tu, su;
    uint8_t *in = guarded(1 << 19, &usable), *iend = in + usable;
    uint8_t *tab = guarded(1 << 16, &tu), *tend = tab + tu;
    uint16_t *sel = (uint16_t *)guarded(1 << 16, &su);
    uint32_t *oend = (uint32_t *)(guarded(1 << 19, &ou) + ou);
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, -1};
    static const size_t big[] = {1024, 4096, 65536};
    for (size_t i = 0; i < su / 2; ++i) sel[i] = i < 17 ? _bzhi_u32(0xFFFF, i) : i < 33 ? 1u << (i - 17) : rnd();
    for (size_t x = 0; x < COUNT(fills); ++x) {
        for (size_t i = 0; i < usable; ++i) in[i] = fills[x] < 0 ? (int)(rnd() & 255) : fills[x];
        for (size_t i = 0; i < tu; ++i) tab[i] = fills[x] < 0 ? (int)(rnd() & 255) : fills[x];
        for (int byte = 0; byte < 2; ++byte)
            for (int kind = 0; kind < KINDS; ++kind) {
                if (!fns[byte][kind][0][0]) continue;
                uint32_t entries = kind >= P16 && kind <= P256 ? perm_entries(kind) : 1024;
                /* the table ends at the guard page; byte tables keep the 3 bytes the gather over-reads */
                job j = {.table = tend - (byte ? entries + 3 : 4 * entries), .mask = entries - 1, .seed = 12345};
                for (int shape = 0; shape < 2; ++shape)
                    for (int si = 0; si < NS; ++si) {
                        j.sel = kind >= MGATHER ? sel : NULL;
                        for (size_t n = 0; n <= 200; ++n)
                            for (size_t a = 0; a < 64; a += si == 2 ? 1 : 63) {
                                j.n = n, j.in = (const uint32_t *)(in + a), j.seed = n * 7 + a;
                                expect(&j, byte, kind, shape, si, oend);
                                j.in = (const uint32_t *)(iend - 4 * n - a);
                                expect(&j, byte, kind, shape, si, oend);
                            }
                        for (size_t s = 0; s < COUNT(big); ++s)
                            for (size_t n = big[s] - 17; n <= big[s] + 17; n += x == 4 && si == 2 && s < 2 ? 1 : 17) {
                                j.n = n, j.in = (const uint32_t *)(iend - 4 * n);
                                expect(&j, byte, kind, shape, si, oend);
                            }
                    }
            }
    }
    printf("PASS: all variants match the scalar model on %llu guarded cases\n", cases);
}

static int counter_open(uint32_t type, uint64_t config) {
    struct perf_event_attr a = {.type = type, .size = sizeof a, .config = config,
                                .exclude_kernel = 1, .exclude_hv = 1};
    return syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
}

#define LANES 2048 /* 8 KB in, 8 KB out */
#define PASSES 128
#define REPS 5
static int cyc_fd, op_fd, ld_fd;
static uint32_t *g_in, *g_out;
static uint16_t *g_sel;
static uint8_t *g_tab;
static volatile uint32_t sink;

/* Best cycles per 16-lane iteration, variants interleaved. */
static void measure(int byte, const int *kinds, int nk, int shape, int si, job j, double *best) {
    for (int v = 0; v < nk; ++v) best[v] = 1e18;
    size_t iters = (j.n + 15) / 16;
    size_t passes = iters ? (PASSES * (LANES / 16)) / iters : 0;
    if (!passes) passes = 1;
    for (int r = 0; r < REPS; ++r)
        for (int v = 0; v < nk; ++v) {
            fn f = fns[byte][kinds[v]][shape][si];
            uint64_t c = counter_read(cyc_fd);
            for (size_t p = 0; p < passes; ++p) {
                j.seed = (uint32_t)(p * 0x2545F491u + r * 77);
                f(&j);
            }
            c = counter_read(cyc_fd) - c;
            double per = (double)c / passes / (iters ? iters : 1);
            if (per < best[v]) best[v] = per;
        }
}

/* Read the whole table once so that a set which fits a cache starts out in it. */
static void warm(size_t bytes) {
    uint32_t s = 0;
    for (int r = 0; r < 2; ++r)
        for (size_t i = 0; i < bytes; i += 64) s += g_tab[i];
    sink = s;
}

static void header(const char *kind, const char *shape, const char *width, int s, size_t a) {
    printf("%s %s %s %2d %9zu", kind, shape, width, s, a);
}

static void columns(const double *best, int nk) {
    for (int v = 0; v < nk; ++v) printf(" %8.2f", best[v]);
    putchar('\n');
    fflush(stdout);
}

int main(void) {
    init_fns();
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i < 64; ++i) ctl[c][i] = i;
        for (int i = 63; i > 0; --i) {
            int k = rnd() % (i + 1);
            uint8_t t = ctl[c][i];
            ctl[c][i] = ctl[c][k], ctl[c][k] = t;
        }
    }
    verify();
    cyc_fd = counter_open(PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES);
    op_fd = counter_open(PERF_TYPE_RAW, 0xC1);   /* AMD retired macro-ops */
    ld_fd = counter_open(PERF_TYPE_RAW, 0x0129); /* AMD load dispatches */
    int stli_fd = counter_open(PERF_TYPE_RAW, 0x0224); /* AMD failed store-to-load forwards */
    if (cyc_fd < 0) return puts("FAIL: perf cycle counter unavailable"), 1;

    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1];
    g_tab = guarded(max + 64, NULL);
    for (size_t i = 0; i < max + 64; i += 4) {
        uint32_t v = rnd();
        memcpy(g_tab + i, &v, 4);
    }
    g_in = (uint32_t *)guarded(4 << 20, NULL);
    g_out = (uint32_t *)guarded(4 << 20, NULL);
    g_sel = (uint16_t *)guarded(1 << 20, NULL);
    for (size_t i = 0; i < 1 << 20; ++i) g_in[i] = rnd();
    memset(g_out, 0, 4 << 20);

    /* macro-ops, load dispatches and failed forwards per iteration, 1 KB table, one lane set in sparse kinds */
    static const int probe[] = {NONE, GATHER, SET, STK, LOOP, INS};
    for (size_t i = 0; i < LANES / 16; ++i) g_sel[i] = 1u << (rnd() & 15);
    warm(1024);
    for (size_t v = 0; v < COUNT(probe); ++v) {
        job j = {.in = g_in, .out = g_out, .n = LANES, .table = g_tab, .mask = 255,
                 .sel = probe[v] >= MGATHER ? g_sel : NULL};
        double ops = 0, loads = 0, stli = 0;
        for (int r = 0; r < 2; ++r) {
            uint64_t o = counter_read(op_fd), l = counter_read(ld_fd), s = counter_read(stli_fd);
            for (int p = 0; p < PASSES; ++p) fns[0][probe[v]][PAR][0](&j);
            ops = (double)(counter_read(op_fd) - o) / PASSES / (LANES / 16);
            loads = (double)(counter_read(ld_fd) - l) / PASSES / (LANES / 16);
            stli = (double)(counter_read(stli_fd) - s) / PASSES / (LANES / 16);
        }
        printf("probe %s %.1f %.1f %.2f\n", names[probe[v]], ops, loads, stli);
    }

    puts("kind  shape width shuffles table_B  cycles per 16 lanes");
    /* dense: none gather set stk [perm] */
    static const size_t sizes[] = {64, 128, 256, 512, 1024, 16 << 10, 512 << 10, 16 << 20, 64 << 20, 256 << 20};
    for (size_t z = 0; z < COUNT(sizes); ++z) {
        uint32_t entries = sizes[z] / 4;
        int kinds[5] = {NONE, GATHER, SET, STK}, nk = 4;
        for (int k = P16; k <= P256; ++k)
            if (perm_entries(k) == entries) kinds[nk++] = k;
        for (int shape = 0; shape < 2; ++shape)
            for (int si = 0; si < NS; ++si) {
                job j = {.in = g_in, .out = g_out, .n = LANES, .table = g_tab, .mask = entries - 1};
                double best[5];
                warm(sizes[z]);
                measure(0, kinds, nk, shape, si, j, best);
                header("dense", shape ? "ser" : "par", "dword", SHUF[si], sizes[z]);
                columns(best, nk);
            }
    }
    /* byte tables read with a scale-1 gather and a 0xFF mask: gather set */
    static const size_t bsizes[] = {1 << 10, 16 << 10, 64 << 10, 512 << 10, 64 << 20};
    static const int bkinds[] = {GATHER, SET};
    for (size_t z = 0; z < COUNT(bsizes); ++z)
        for (int shape = 0; shape < 2; ++shape)
            for (int si = 0; si < NS; ++si) {
                job j = {.in = g_in, .out = g_out, .n = LANES, .table = g_tab, .mask = bsizes[z] - 1};
                double best[2];
                warm(bsizes[z]);
                measure(1, bkinds, 2, shape, si, j, best);
                header("dense", shape ? "ser" : "par", "byte", SHUF[si], bsizes[z]);
                columns(best, 2);
            }
    /* sparse: set lanes per mask (17 = random 0..16): mgather cge loop set ins */
    static const int counts[] = {0, 1, 2, 4, 8, 12, 16, 17};
    static const int skinds[] = {MGATHER, CGE, LOOP, SET, INS};
    static const size_t ssizes[] = {1 << 10, 16 << 10, 512 << 10, 64 << 20};
    for (size_t c = 0; c < COUNT(counts); ++c) {
        for (size_t i = 0; i < (1 << 20) / 2; ++i) {
            int want = counts[c] > 16 ? (int)(rnd() % 17) : counts[c];
            uint16_t m = 0;
            while (_mm_popcnt_u32(m) < want) m |= 1u << (rnd() & 15);
            g_sel[i] = m;
        }
        for (size_t z = 0; z < COUNT(ssizes); ++z)
            for (int shape = 0; shape < 2; ++shape)
                for (int si = 0; si < NS; si += si ? 1 : 2) { /* 0, 16, 32, 64 shuffles */
                    job j = {.in = g_in, .out = g_out, .n = LANES, .table = g_tab,
                             .mask = ssizes[z] / 4 - 1, .sel = g_sel};
                    double best[5];
                    warm(ssizes[z]);
                    measure(0, skinds, 5, shape, si, j, best);
                    printf("sparse %s %d %2d %9zu", shape ? "ser" : "par", counts[c], SHUF[si], ssizes[z]);
                    columns(best, 5);
                }
    }
    /* call lengths in lanes, 16 KB table: gather set (cycles per 16 lanes; whole call for n = 0) */
    static uint32_t mixed[4096];
    for (size_t i = 0; i < COUNT(mixed); ++i) mixed[i] = rnd() % 257;
    static const int lkinds[] = {GATHER, SET};
    warm(16 << 10);
    for (size_t li = 0; li < COUNT(BENCH_LENS); ++li)
        for (int si = 0; si < NS; si += 3)
            for (int a = 0; a < 2; ++a) {
                job j = {.in = (const uint32_t *)((const uint8_t *)g_in + a), .out = g_out, .n = BENCH_LENS[li],
                         .table = g_tab, .mask = 4095};
                double best[2];
                if (j.n >= (1 << 20)) j.n = (1 << 20) - 16;
                measure(0, lkinds, 2, PAR, si, j, best);
                printf("len %zu %d %2d", BENCH_LENS[li], a, SHUF[si]);
                columns(best, 2);
            }
    for (int si = 0; si < NS; si += 3) {
        double best[2] = {1e18, 1e18};
        for (int r = 0; r < REPS; ++r)
            for (int v = 0; v < 2; ++v) {
                uint64_t c = counter_read(cyc_fd), lanes = 0;
                for (size_t i = 0; i < COUNT(mixed); ++i) {
                    job j = {.in = g_in + i, .out = g_out, .n = mixed[i], .table = g_tab, .mask = 4095, .seed = i * 977};
                    fns[0][lkinds[v]][PAR][si](&j);
                    lanes += mixed[i];
                }
                double per = 16.0 * (counter_read(cyc_fd) - c) / lanes;
                if (per < best[v]) best[v] = per;
            }
        printf("len mixed 0 %2d", SHUF[si]);
        columns(best, 2);
    }
    return 0;
}
