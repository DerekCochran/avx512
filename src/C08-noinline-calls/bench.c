/* C08: what a non-inlined per-block helper costs a ZMM loop.
 * Each 64-byte block goes through one helper (ASCII fold, then W add/xor rounds). The caller keeps
 * K probe broadcasts and S vector accumulators live, and counts bytes equal to any probe. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define AI static inline __attribute__((always_inline))

enum { INL, CALL, ABI, PTR, MODES };
static const char *mode_names[MODES] = {"inl", "call", "abi", "ptr"};

AI __m512i work(__m512i x, const int w) {
    __mmask64 up = _mm512_cmple_epu8_mask(_mm512_sub_epi8(x, _mm512_set1_epi8('A')), _mm512_set1_epi8(25));
    x = _mm512_mask_add_epi8(x, up, x, _mm512_set1_epi8(32));
#pragma GCC unroll 32
    for (int i = 0; i < w; ++i)
        x = _mm512_xor_si512(_mm512_add_epi8(x, _mm512_set1_epi8(0x25)), _mm512_set1_epi8(0x5A));
    return x;
}

typedef __m512i (*step_fn)(__m512i);
#define HELPERS(w)                                                                                 \
    NI __m512i call_##w(__m512i x) { return work(x, w); }                                          \
    static __attribute__((noipa)) __m512i abi_##w(__m512i x) { return work(x, w); }                \
    static step_fn volatile ptr_##w = call_##w;
HELPERS(1)
HELPERS(8)
HELPERS(32)

static uint8_t probe_bytes[16] = {0x00, 0x7F, 0x80, 0xFF, 7, 31, 64, 97, 101, 122, 150, 170, 190, 200, 220, 240};

AI __m512i apply(__m512i x, const int w, const int mode, step_fn f) {
    if (mode == INL) return work(x, w);
    if (mode == CALL) return w == 1 ? call_1(x) : w == 8 ? call_8(x) : call_32(x);
    if (mode == ABI) return w == 1 ? abi_1(x) : w == 8 ? abi_8(x) : abi_32(x);
    return f(x);
}

AI uint64_t kernel(const uint8_t *p, size_t n, const int K, const int S, const int W, const int mode) {
    step_fn f = mode != PTR ? 0 : W == 1 ? ptr_1 : W == 8 ? ptr_8 : ptr_32;
    __m512i probe[16], acc[8];
#pragma GCC unroll 16
    for (int k = 0; k < K; ++k) probe[k] = _mm512_set1_epi8(probe_bytes[k]);
#pragma GCC unroll 8
    for (int s = 0; s < S; ++s) acc[s] = _mm512_setzero_si512();
    uint64_t count = 0;
    for (size_t i = 0; i < n; i += 64) {
        __mmask64 valid = n - i >= 64 ? ~0ULL : ~0ULL >> (64 - (n - i));
        __m512i x = n - i >= 64 ? _mm512_loadu_si512(p + i) : _mm512_maskz_loadu_epi8(valid, p + i);
        __m512i r = apply(x, W, mode, f);
        __mmask64 hit = 0;
#pragma GCC unroll 16
        for (int k = 0; k < K; ++k) hit |= _mm512_cmpeq_epi8_mask(r, probe[k]);
        count += _mm_popcnt_u64(hit & valid);
#pragma GCC unroll 8
        for (int s = 0; s < S; ++s) acc[s] = _mm512_add_epi8(acc[s], s ? acc[s - 1] : r);
    }
    __m512i total = _mm512_setzero_si512();
#pragma GCC unroll 8
    for (int s = 0; s < S; ++s)
        total = _mm512_add_epi64(total, _mm512_sad_epu8(acc[s], _mm512_setzero_si512()));
    return count << 32 ^ _mm512_reduce_add_epi64(total);
}

static uint64_t reference(const uint8_t *p, size_t n, int K, int S, int W) {
    uint8_t acc[8][64] = {{0}};
    uint64_t count = 0, total = 0;
    for (size_t i = 0; i < n; i += 64)
        for (int j = 0; j < 64; ++j) {
            uint8_t b = i + j < n ? p[i + j] : 0;
            if (b >= 'A' && b <= 'Z') b += 32;
            for (int w = 0; w < W; ++w) b = (uint8_t)(b + 0x25) ^ 0x5A;
            int hit = 0;
            for (int k = 0; k < K; ++k) hit |= b == probe_bytes[k];
            if (i + j < n) count += hit;
            for (int s = 0; s < S; ++s) acc[s][j] += s ? acc[s - 1][j] : b;
        }
    for (int s = 0; s < S; ++s)
        for (int j = 0; j < 64; ++j) total += acc[s][j];
    return count << 32 ^ total;
}

#define CONFIGS_S(X, k, s) X(k, s, 1) X(k, s, 8) X(k, s, 32)
#define CONFIGS_K(X, k) CONFIGS_S(X, k, 0) CONFIGS_S(X, k, 4) CONFIGS_S(X, k, 8)
#define CONFIGS(X) CONFIGS_K(X, 1) CONFIGS_K(X, 4) CONFIGS_K(X, 8) CONFIGS_K(X, 16)

#define DEFINE(k, s, w)                                                                            \
    NI uint64_t inl_##k##_##s##_##w(const uint8_t *p, size_t n) { return kernel(p, n, k, s, w, INL); }   \
    NI uint64_t call_##k##_##s##_##w(const uint8_t *p, size_t n) { return kernel(p, n, k, s, w, CALL); } \
    NI uint64_t abi_##k##_##s##_##w(const uint8_t *p, size_t n) { return kernel(p, n, k, s, w, ABI); }   \
    NI uint64_t ptr_##k##_##s##_##w(const uint8_t *p, size_t n) { return kernel(p, n, k, s, w, PTR); }
CONFIGS(DEFINE)

typedef uint64_t (*fn)(const uint8_t *, size_t);
static const struct config {
    int k, s, w;
    fn f[MODES];
} configs[] = {
#define ROW(k, s, w) {k, s, w, {inl_##k##_##s##_##w, call_##k##_##s##_##w, abi_##k##_##s##_##w, ptr_##k##_##s##_##w}},
    CONFIGS(ROW)
};

static unsigned long long cases;

static void expect(const struct config *c, const uint8_t *p, size_t n) {
    uint64_t want = reference(p, n, c->k, c->s, c->w);
    for (int m = 0; m < MODES; ++m)
        if (c->f[m](p, n) != want)
            printf("FAIL %s K %d S %d W %d len %zu align %zu\n", mode_names[m], c->k, c->s, c->w, n,
                   (size_t)p & 63), exit(1);
    ++cases;
}

static void verify(void) {
    size_t usable;
    uint8_t *b = guarded(8192, &usable), *end = b + usable;
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, -1};
    for (size_t f = 0; f < COUNT(fills); ++f) {
        for (size_t i = 0; i < usable; ++i) b[i] = fills[f] < 0 ? (int)(rnd() & 255) : fills[f];
        for (size_t c = 0; c < COUNT(configs); ++c) {
            /* random data: every length past 4 vectors at every offset; fills: three offsets */
            for (size_t n = 0; n <= 260; ++n)
                for (size_t a = 0; a < 64; a += fills[f] < 0 ? 1 : 31)
                    expect(&configs[c], b + a, n), expect(&configs[c], end - n - a, n);
            for (size_t n = 4096 - 65; n <= 4096 + 65; n += 5)
                expect(&configs[c], b + 1, n), expect(&configs[c], end - n, n);
        }
    }
    printf("PASS: all variants match scalar reference on %llu guarded cases\n", cases);
}

static int counter(uint32_t type, uint64_t config) {
    struct perf_event_attr a = {.type = type, .size = sizeof a, .config = config,
                                .exclude_kernel = 1, .exclude_hv = 1};
    return syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
}

static double time_calls(fn f, const uint8_t *p, size_t len, size_t calls) {
    uint64_t sum = 0;
    double t0 = now_ns();
    for (size_t i = 0; i < calls; ++i) {
        const uint8_t *q = p;
        __asm__ volatile("" : "+r"(q));
        sum += f(q, len);
    }
    double t = now_ns() - t0;
    __asm__ volatile("" : : "r"(sum));
    return t;
}

/* Core cycles and ns per 64 B block for every configuration, 16 KB in L1. Cycles do not depend
 * on the clock the core happens to run at. */
static void peak(const uint8_t *data, size_t align) {
    const size_t len = 16384, calls = 256, blocks = calls * len / 64;
    static double best[COUNT(configs)][MODES], cyc[COUNT(configs)][MODES];
    int fd = counter(PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES);
    for (size_t c = 0; c < COUNT(configs); ++c)
        for (int m = 0; m < MODES; ++m) best[c][m] = cyc[c][m] = 1e18;
    for (int r = 0; r < 7; ++r)
        for (size_t c = 0; c < COUNT(configs); ++c)
            for (int m = 0; m < MODES; ++m) {
                uint64_t before = counter_read(fd);
                double ns = time_calls(configs[c].f[m], data + align, len, calls) / blocks;
                double cy = (double)(counter_read(fd) - before) / blocks;
                if (ns < best[c][m]) best[c][m] = ns;
                if (cy < cyc[c][m]) cyc[c][m] = cy;
            }
    for (size_t c = 0; c < COUNT(configs); ++c) {
        printf("peak %2d %d %2d %zu", configs[c].k, configs[c].s, configs[c].w, align);
        for (int m = 0; m < MODES; ++m) printf(" %8.2f", fd < 0 ? 0 : cyc[c][m]);
        for (int m = 0; m < MODES; ++m) printf(" %7.3f", best[c][m]);
        putchar('\n');
    }
    close(fd);
    fflush(stdout);
}

/* Per block: instructions, cycles, load dispatches, store dispatches, STLF hits (AMD raw events). */
static void counts(const uint8_t *data) {
    int fd[] = {counter(PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS),
                counter(PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES), counter(PERF_TYPE_RAW, 0x0129),
                counter(PERF_TYPE_RAW, 0x0229), counter(PERF_TYPE_RAW, 0x35)};
    const size_t len = 16384, calls = 1024, blocks = calls * len / 64;
    for (size_t c = 0; c < COUNT(configs); ++c)
        for (int m = 0; m < MODES; ++m) {
            printf("count %2d %d %2d %s", configs[c].k, configs[c].s, configs[c].w, mode_names[m]);
            for (size_t e = 0; e < COUNT(fd); ++e) {
                time_calls(configs[c].f[m], data, len, 16);
                uint64_t before = counter_read(fd[e]);
                time_calls(configs[c].f[m], data, len, calls);
                uint64_t got = counter_read(fd[e]) - before;
                if (fd[e] < 0) printf(" -");
                else printf(" %.2f", (double)got / blocks);
            }
            putchar('\n');
        }
}

/* Best ns per call over buffers covering `set` bytes, visited in shuffled order. */
static void run(const struct config *c, const uint8_t *data, size_t set, size_t len, int mixed, size_t align) {
    size_t stride = ((mixed ? 256 : len) + 127) / 64 * 64;
    if (stride > set) return;
    size_t cnt = set / stride, min = (1 << 20) / stride + 64;
    uint32_t *order = malloc((cnt + min) * sizeof *order), *lens = malloc(cnt * sizeof *lens);
    size_t m = visit_order(order, cnt, min);
    for (size_t i = 0; i < cnt; ++i) lens[i] = mixed ? rnd() % 257 : len;
    double best[MODES] = {1e18, 1e18, 1e18, 1e18};
    for (int r = 0; r < 3; ++r)
        for (int v = 0; v < MODES; ++v) {
            uint64_t s = 0;
            double t0 = now_ns();
            for (size_t i = 0; i < m; ++i) s += c->f[v](data + order[i] * stride + align, lens[order[i]]);
            double ns = (now_ns() - t0) / m;
            __asm__ volatile("" : : "r"(s));
            if (ns < best[v]) best[v] = ns;
        }
    char l[24] = "mixed";
    if (!mixed) snprintf(l, sizeof l, "%zu", len);
    printf("sum %2d %d %2d %7s %zu %7zu", c->k, c->s, c->w, l, align, set >> 10);
    for (int v = 0; v < MODES; ++v) printf(" %10.2f", best[v]);
    putchar('\n');
    fflush(stdout);
    free(order), free(lens);
}

int main(void) {
    verify();
    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1];
    uint8_t *data = guarded(max + 64, NULL);
    for (size_t i = 0; i < max + 64; ++i) data[i] = rnd();
    puts("peak K S W align: cycles per 64 B block for inl call abi ptr, then ns per block");
    peak(data, 0);
    peak(data, 1);
    puts("count K S W variant: per block instructions cycles loads stores stlf");
    counts(data);
    puts("sum K S W len align set_KB: ns per call for inl call abi ptr");
    for (size_t c = 0; c < COUNT(configs); ++c) {
        const struct config *g = &configs[c];
        if (!(g->k == 4 && g->s == 0 && g->w == 1) && !(g->k == 8 && g->s == 4 && g->w == 8)) continue;
        for (size_t li = 0; li <= COUNT(BENCH_LENS); ++li)
            for (size_t a = 0; a < 2; ++a)
                for (size_t si = 0; si < COUNT(BENCH_SETS); ++si)
                    if (li < COUNT(BENCH_LENS)) run(g, data, BENCH_SETS[si], BENCH_LENS[li], 0, a);
                    else run(g, data, BENCH_SETS[si], 0, 1, a);
    }
    return 0;
}
