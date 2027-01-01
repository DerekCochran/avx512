/* C03: summing bytes with vpsadbw, vpdpbusd against ones, or both alternating. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define AI static inline __attribute__((always_inline))

/* `dp` selects vpdpbusd (u32 lanes) over vpsadbw (u64 lanes). */
AI __m512i add(__m512i acc, __m512i x, int dp) {
    return dp ? _mm512_dpbusd_epi32(acc, x, _mm512_set1_epi8(1))
              : _mm512_add_epi64(acc, _mm512_sad_epu8(x, _mm512_setzero_si512()));
}

/* u32 lanes are widened to u64 before accumulators are combined. */
AI __m512i widen(__m512i a, int dp) {
    return dp ? _mm512_add_epi64(_mm512_and_si512(a, _mm512_set1_epi64(0xFFFFFFFF)), _mm512_srli_epi64(a, 32))
              : a;
}

/* Bit j of `dp` picks the instruction for accumulator j. */
AI uint64_t sum(const uint8_t *p, size_t n, const int ways, const unsigned dp) {
    __m512i acc[8];
#pragma GCC unroll 8
    for (int j = 0; j < ways; ++j) acc[j] = _mm512_setzero_si512();
    for (; n >= 64 * (size_t)ways; p += 64 * ways, n -= 64 * ways)
#pragma GCC unroll 8
        for (int j = 0; j < ways; ++j) acc[j] = add(acc[j], _mm512_loadu_si512(p + 64 * j), dp >> j & 1);
    for (; n >= 64; p += 64, n -= 64) acc[0] = add(acc[0], _mm512_loadu_si512(p), dp & 1);
    if (n) acc[0] = add(acc[0], _mm512_maskz_loadu_epi8(~0ULL >> (64 - n), p), dp & 1);
    __m512i total = widen(acc[0], dp & 1);
#pragma GCC unroll 8
    for (int j = 1; j < ways; ++j) total = _mm512_add_epi64(total, widen(acc[j], dp >> j & 1));
    return _mm512_reduce_add_epi64(total);
}

#define VARIANT(name, ways, dp) NI uint64_t name(const uint8_t *p, size_t n) { return sum(p, n, ways, dp); }
VARIANT(sad1, 1, 0)
VARIANT(sad4, 4, 0)
VARIANT(sad8, 8, 0)
VARIANT(dp1, 1, 1)
VARIANT(dp4, 4, 0xF)
VARIANT(dp8, 8, 0xFF)
VARIANT(alt4, 4, 0xA) /* sad, dp, sad, dp */
VARIANT(alt8, 8, 0xAA)

typedef uint64_t (*fn)(const uint8_t *, size_t);
static const fn fns[] = {sad1, sad4, sad8, dp1, dp4, dp8, alt4, alt8};
static const char *names[] = {"sad1", "sad4", "sad8", "dp1", "dp4", "dp8", "alt4", "alt8"};
#define NF ((int)COUNT(fns))

static unsigned long long cases;

static void expect(const uint8_t *p, size_t n) {
    uint64_t want = 0;
    for (size_t i = 0; i < n; ++i) want += p[i];
    for (int v = 0; v < NF; ++v)
        if (fns[v](p, n) != want)
            printf("FAIL %s len %zu align %zu\n", names[v], n, (size_t)p & 63), exit(1);
    ++cases;
}

static void verify(void) {
    size_t usable;
    uint8_t *b = guarded((1 << 20) + 4096, &usable), *end = b + usable;
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, -1};
    static const size_t big[] = {4096, 65536, 1 << 20};
    for (size_t f = 0; f < COUNT(fills); ++f) {
        for (size_t i = 0; i < usable; ++i) b[i] = fills[f] < 0 ? (int)(rnd() & 255) : fills[f];
        for (size_t n = 0; n <= 1200; ++n)
            for (size_t a = 0; a < 64; ++a) expect(b + a, n), expect(end - n - a, n);
        for (size_t s = 0; s < COUNT(big); ++s)
            for (size_t n = big[s] - 65; n <= big[s] + 65; ++n) expect(b + (n & 63), n), expect(end - n, n);
    }
    printf("PASS: sums match scalar reference on %llu guarded cases\n", cases);
}

/* All-0xFF input: one 1 MB file mapped repeatedly, so it costs 1 MB of memory. */
static void overflow(void) {
    const size_t chunk = 1 << 20, total = 2100 * chunk;
    int f = memfd_create("ff", 0);
    uint8_t *fill = malloc(chunk);
    memset(fill, 0xFF, chunk);
    if (f < 0 || write(f, fill, chunk) != (ssize_t)chunk) perror("memfd"), exit(1);
    uint8_t *p = mmap(NULL, total, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) perror("overflow mmap"), exit(1);
    for (size_t at = 0; at < total; at += chunk)
        if (mmap(p + at, chunk, PROT_READ, MAP_SHARED | MAP_FIXED, f, 0) == MAP_FAILED)
            perror("overflow mmap"), exit(1);
    /* MB of input, either side of 2^32 per u32 lane for 1, 4 and 8 accumulators. */
    static const size_t mb[] = {200, 300, 1000, 1100, 2100};
    for (size_t i = 0; i < COUNT(mb); ++i) {
        size_t n = mb[i] * chunk;
        printf("overflow %zu MB of 0xFF:", mb[i]);
        for (int v = 0; v < NF; ++v)
            printf(" %s=%s", names[v], fns[v](p, n) == 255 * (uint64_t)n ? "exact" : "WRONG");
        putchar('\n');
    }
    munmap(p, total);
    close(f), free(fill);
}

static int cycles_open(void) {
    struct perf_event_attr a = {.type = PERF_TYPE_HARDWARE, .size = sizeof a,
                                .config = PERF_COUNT_HW_CPU_CYCLES, .exclude_kernel = 1, .exclude_hv = 1};
    return syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
}

/* Register-only loops of 8 instructions with no loads, so only latency and execution ports limit
 * them. c1: one dependency chain; c8: eight. zmm0 = all ones bits, zmm9 = 1 per byte, zmm10 = 0. */
#define SAD(r) "vpsadbw %%zmm10, %%zmm" #r ", %%zmm" #r "\n\t"
#define DP(r) "vpdpbusd %%zmm9, %%zmm0, %%zmm" #r "\n\t"
#define PORTS(name, body)                                                                          \
    NI void name(size_t iters) {                                                                   \
        __asm__ volatile("vpxorq %%zmm10, %%zmm10, %%zmm10\n\t"                                    \
                         "vpternlogd $255, %%zmm0, %%zmm0, %%zmm0\n\t"                             \
                         "vpabsb %%zmm0, %%zmm9\n\t"                                               \
                         "vmovdqa64 %%zmm0, %%zmm1\n\t" "vmovdqa64 %%zmm0, %%zmm2\n\t"             \
                         "vmovdqa64 %%zmm0, %%zmm3\n\t" "vmovdqa64 %%zmm0, %%zmm4\n\t"             \
                         "vmovdqa64 %%zmm0, %%zmm5\n\t" "vmovdqa64 %%zmm0, %%zmm6\n\t"             \
                         "vmovdqa64 %%zmm0, %%zmm7\n\t" "vmovdqa64 %%zmm0, %%zmm8\n\t"             \
                         ".p2align 6\n1:\n\t" body "dec %0\n\t" "jnz 1b\n\t" "vzeroupper"          \
                         : "+r"(iters) : : "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", \
                           "xmm7", "xmm8", "xmm9", "xmm10", "cc");                                 \
    }
PORTS(sad_c1, SAD(1) SAD(1) SAD(1) SAD(1) SAD(1) SAD(1) SAD(1) SAD(1))
PORTS(dp_c1, DP(1) DP(1) DP(1) DP(1) DP(1) DP(1) DP(1) DP(1))
PORTS(sad_c8, SAD(1) SAD(2) SAD(3) SAD(4) SAD(5) SAD(6) SAD(7) SAD(8))
PORTS(dp_c8, DP(1) DP(2) DP(3) DP(4) DP(5) DP(6) DP(7) DP(8))
PORTS(mix_c8, SAD(1) DP(2) SAD(3) DP(4) SAD(5) DP(6) SAD(7) DP(8))

static void ports(int fd) {
    static void (*const f[])(size_t) = {sad_c1, dp_c1, sad_c8, dp_c8, mix_c8};
    static const char *n[] = {"sad_c1", "dp_c1", "sad_c8", "dp_c8", "mix_c8"};
    for (size_t i = 0; i < COUNT(f); ++i) {
        double best = 0;
        for (int r = 0; r < 5; ++r) {
            uint64_t c = counter_read(fd);
            f[i](1000000);
            c = counter_read(fd) - c;
            if (c && 8e6 / c > best) best = 8e6 / c;
        }
        if (fd < 0) printf("ports %s -\n", n[i]);
        else printf("ports %s %.2f\n", n[i], best);
    }
}

/* Best ns per call over buffers covering `set` bytes, visited in shuffled order. */
static void run(const uint8_t *data, size_t set, size_t len, int mixed, size_t align) {
    size_t stride = ((mixed ? 256 : len) + 127) / 64 * 64;
    if (stride > set) return;
    size_t cnt = set / stride, min = (1 << 22) / stride + 64;
    uint32_t *order = malloc((cnt + min) * sizeof *order), *lens = malloc(cnt * sizeof *lens);
    size_t m = visit_order(order, cnt, min);
    for (size_t i = 0; i < cnt; ++i) lens[i] = mixed ? rnd() % 257 : len;
    double best[COUNT(fns)];
    for (int v = 0; v < NF; ++v) best[v] = 1e18;
    for (int r = 0; r < 5; ++r)
        for (int v = 0; v < NF; ++v) {
            uint64_t s = 0;
            double t0 = now_ns();
            for (size_t i = 0; i < m; ++i) s += fns[v](data + order[i] * stride + align, lens[order[i]]);
            double ns = (now_ns() - t0) / m;
            __asm__ volatile("" : : "r"(s));
            if (ns < best[v]) best[v] = ns;
        }
    char l[24] = "mixed";
    if (!mixed) snprintf(l, sizeof l, "%zu", len);
    printf("sum %7s %2zu %7zu", l, align, set >> 10);
    for (int v = 0; v < NF; ++v) printf(" %10.2f", best[v]);
    putchar('\n');
    fflush(stdout);
    free(order), free(lens);
}

/* One L1-resident buffer summed repeatedly: the peak rate. */
static void peak(const uint8_t *data, size_t len, size_t align) {
    size_t calls = (64u << 20) / len;
    double best[COUNT(fns)];
    for (int v = 0; v < NF; ++v) best[v] = 0;
    for (int r = 0; r < 7; ++r)
        for (int v = 0; v < NF; ++v) {
            uint64_t s = 0;
            double t0 = now_ns();
            for (size_t i = 0; i < calls; ++i) {
                const uint8_t *p = data + align;
                __asm__ volatile("" : "+r"(p)); /* stop the call being hoisted */
                s += fns[v](p, len);
            }
            double rate = (double)calls * len / (now_ns() - t0);
            __asm__ volatile("" : : "r"(s));
            if (rate > best[v]) best[v] = rate;
        }
    printf("peak %6zu %2zu     -", len, align);
    for (int v = 0; v < NF; ++v) printf(" %10.1f", best[v]);
    putchar('\n');
}

int main(void) {
    verify();
    overflow();
    ports(cycles_open());
    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1];
    uint8_t *data = guarded(max + 64, NULL);
    for (size_t i = 0; i < max + 64; ++i) data[i] = rnd();
    printf("    len al  set_KB");
    for (int v = 0; v < NF; ++v) printf(" %10s", names[v]);
    puts("  (sum rows: ns/call; peak rows: GB/s)");
    static const size_t aligns[] = {0, 1};
    for (size_t len = 8192; len <= 32768; len *= 2)
        for (size_t a = 0; a < COUNT(aligns); ++a) peak(data, len, aligns[a]);
    for (size_t li = 0; li <= COUNT(BENCH_LENS); ++li)
        for (size_t a = 0; a < COUNT(aligns); ++a)
            for (size_t si = 0; si < COUNT(BENCH_SETS); ++si)
                if (li < COUNT(BENCH_LENS)) run(data, BENCH_SETS[si], BENCH_LENS[li], 0, aligns[a]);
                else run(data, BENCH_SETS[si], 0, 1, aligns[a]);
    return 0;
}
