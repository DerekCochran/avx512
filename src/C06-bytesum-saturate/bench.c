/* C06: byte sum with vpdpbusd (wraps) vs vpdpbusds (saturates): exact range and speed. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define AI static inline __attribute__((always_inline))

enum { SAD, WRAP, SATS }; /* vpsadbw (u64 lanes), vpdpbusd, vpdpbusds (32-bit lanes) */

AI __m512i add(__m512i acc, __m512i x, const int op) {
    if (op == SAD) return _mm512_add_epi64(acc, _mm512_sad_epu8(x, _mm512_setzero_si512()));
    if (op == WRAP) return _mm512_dpbusd_epi32(acc, x, _mm512_set1_epi8(1));
    return _mm512_dpbusds_epi32(acc, x, _mm512_set1_epi8(1));
}

/* Lanes zero-extended to u64 before they are summed. */
AI __m512i widen(__m512i a, const int op) {
    return op == SAD ? a
                     : _mm512_add_epi64(_mm512_and_si512(a, _mm512_set1_epi64(0xFFFFFFFF)), _mm512_srli_epi64(a, 32));
}

AI __mmask64 first(size_t n) { return _bzhi_u64(~0ULL, n); }

/* `ways` accumulators, one instruction. `reduce32` folds with _mm512_reduce_add_epi32 instead. */
AI uint64_t sum(const uint8_t *p, size_t n, const int ways, const int op, const int reduce32) {
    __m512i acc[4];
#pragma GCC unroll 4
    for (int j = 0; j < ways; ++j) acc[j] = _mm512_setzero_si512();
    for (; n >= 64 * (size_t)ways; p += 64 * ways, n -= 64 * ways)
#pragma GCC unroll 4
        for (int j = 0; j < ways; ++j) acc[j] = add(acc[j], _mm512_loadu_si512(p + 64 * j), op);
    for (; n >= 64; p += 64, n -= 64) acc[0] = add(acc[0], _mm512_loadu_si512(p), op);
    if (n) acc[0] = add(acc[0], _mm512_maskz_loadu_epi8(first(n), p), op);
    if (reduce32) return (uint64_t)_mm512_reduce_add_epi32(acc[0]);
    __m512i total = widen(acc[0], op);
#pragma GCC unroll 4
    for (int j = 1; j < ways; ++j) total = _mm512_add_epi64(total, widen(acc[j], op));
    return _mm512_reduce_add_epi64(total);
}

/* The two-cursor shape of sz_bytesum_icelake below 1 MiB: vpsadbw forward, `op` backward over
 * aligned 64 B blocks, masked head (vpsadbw) and tail (`op`). */
AI uint64_t two_ended(const uint8_t *p, size_t n, const int op) {
    size_t head = -(uintptr_t)p & 63;
    if (head > n) head = n;
    size_t tail = (n - head) & 63, body = n - head - tail;
    const uint8_t *lo = p + head, *hi = lo + body;
    __m512i zero = _mm512_setzero_si512();
    __m512i fwd = add(zero, _mm512_maskz_loadu_epi8(first(head), p), SAD);
    __m512i back = add(zero, _mm512_maskz_loadu_epi8(first(tail), hi), op);
    while (hi - lo >= 128) {
        hi -= 64;
        back = add(back, _mm512_load_si512(hi), op);
        fwd = add(fwd, _mm512_load_si512(lo), SAD);
        lo += 64;
    }
    if (hi > lo) fwd = add(fwd, _mm512_load_si512(lo), SAD);
    uint64_t r = _mm512_reduce_add_epi64(fwd);
    return r + (op == SAD ? (uint64_t)_mm512_reduce_add_epi64(back) : (uint64_t)_mm512_reduce_add_epi32(back));
}

#define VARIANT(name, ...) NI uint64_t name(const uint8_t *p, size_t n) { return __VA_ARGS__; }
VARIANT(sad4, sum(p, n, 4, SAD, 0))
VARIANT(dp1, sum(p, n, 1, WRAP, 0))
VARIANT(dps1, sum(p, n, 1, SATS, 0))
VARIANT(dp4, sum(p, n, 4, WRAP, 0))
VARIANT(dps4, sum(p, n, 4, SATS, 0))
VARIANT(two_sad, two_ended(p, n, SAD))
VARIANT(two_dp, two_ended(p, n, WRAP))
VARIANT(two_dps, two_ended(p, n, SATS))
VARIANT(dp1_r32, sum(p, n, 1, WRAP, 1)) /* correctness limits only, not timed */

typedef uint64_t (*fn)(const uint8_t *, size_t);
static const fn fns[] = {sad4, dp1, dps1, dp4, dps4, two_sad, two_dp, two_dps, dp1_r32};
static const char *names[] = {"sad4", "dp1", "dps1", "dp4", "dps4", "two_sad", "two_dp", "two_dps", "dp1_r32"};
#define NF ((int)COUNT(fns))
#define TIMED (NF - 1)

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

/* One dpbusd/dpbusds step on a single lane value: accumulator, byte of operand a, byte of operand b. */
static void lanes(void) {
    static const struct { int32_t acc; uint8_t a, b; } t[] = {
        {0, 0xFF, 1}, {0, 1, 0xFF}, {INT32_MAX - 1019, 0xFF, 1}, {INT32_MAX, 0xFF, 1}, {INT32_MIN, 0xFF, 0x80},
    };
    for (size_t i = 0; i < COUNT(t); ++i) {
        volatile int32_t acc = t[i].acc;
        volatile uint8_t a = t[i].a, b = t[i].b;
        __m512i s = _mm512_set1_epi32(acc), x = _mm512_set1_epi8(a), y = _mm512_set1_epi8(b);
        printf("lane %d %u %u %d %d\n", t[i].acc, t[i].a, t[i].b,
               _mm_cvtsi128_si32(_mm512_castsi512_si128(_mm512_dpbusd_epi32(s, x, y))),
               _mm_cvtsi128_si32(_mm512_castsi512_si128(_mm512_dpbusds_epi32(s, x, y))));
    }
}

/* All-0xFF input: one 1 MB file mapped repeatedly, so it costs 1 MB of memory. */
static void limits(void) {
    const size_t chunk = 1 << 20, total = 1100 * chunk;
    int f = memfd_create("ff", 0);
    uint8_t *fill = malloc(chunk);
    memset(fill, 0xFF, chunk);
    if (f < 0 || write(f, fill, chunk) != (ssize_t)chunk) perror("memfd"), exit(1);
    uint8_t *p = mmap(NULL, total, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) perror("limits mmap"), exit(1);
    for (size_t at = 0; at < total; at += chunk)
        if (mmap(p + at, chunk, PROT_READ, MAP_SHARED | MAP_FIXED, f, 0) == MAP_FAILED)
            perror("limits mmap"), exit(1);
    /* Each limit (last exact length) and the next length up. */
    static const size_t len[] = {
        8421504, 8421505,       /* signed 32-bit total */
        16843008, 16843264,     /* two-ended: half of the input in the signed total */
        134744064, 134744128,   /* one saturating accumulator */
        269488128, 269488192,   /* one wrapping accumulator */
        538976256, 538976320,   /* four saturating */
        1077952512, 1077952576, /* four wrapping */
    };
    for (size_t i = 0; i < COUNT(len); ++i) {
        printf("limit %zu", len[i]);
        for (int v = 0; v < NF; ++v) {
            uint64_t got = fns[v](p, len[i]), want = 255 * (uint64_t)len[i];
            printf(" %s=%s", names[v], got == want ? "exact" : got < want ? "LOW" : "HIGH");
        }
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

/* Register-only loops of 8 instructions: one dependency chain (c1) or eight (c8). */
#define DP(r) "vpdpbusd %%zmm9, %%zmm0, %%zmm" #r "\n\t"
#define DPS(r) "vpdpbusds %%zmm9, %%zmm0, %%zmm" #r "\n\t"
#define PORTS(name, body)                                                                          \
    NI void name(size_t iters) {                                                                   \
        __asm__ volatile("vpternlogd $255, %%zmm0, %%zmm0, %%zmm0\n\t"                             \
                         "vpabsb %%zmm0, %%zmm9\n\t"                                               \
                         "vpxorq %%zmm1, %%zmm1, %%zmm1\n\t" "vpxorq %%zmm2, %%zmm2, %%zmm2\n\t"   \
                         "vpxorq %%zmm3, %%zmm3, %%zmm3\n\t" "vpxorq %%zmm4, %%zmm4, %%zmm4\n\t"   \
                         "vpxorq %%zmm5, %%zmm5, %%zmm5\n\t" "vpxorq %%zmm6, %%zmm6, %%zmm6\n\t"   \
                         "vpxorq %%zmm7, %%zmm7, %%zmm7\n\t" "vpxorq %%zmm8, %%zmm8, %%zmm8\n\t"   \
                         ".p2align 6\n1:\n\t" body "dec %0\n\t" "jnz 1b\n\t" "vzeroupper"          \
                         : "+r"(iters) : : "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", \
                           "xmm7", "xmm8", "xmm9", "cc");                                          \
    }
PORTS(dp_c1, DP(1) DP(1) DP(1) DP(1) DP(1) DP(1) DP(1) DP(1))
PORTS(dps_c1, DPS(1) DPS(1) DPS(1) DPS(1) DPS(1) DPS(1) DPS(1) DPS(1))
PORTS(dp_c8, DP(1) DP(2) DP(3) DP(4) DP(5) DP(6) DP(7) DP(8))
PORTS(dps_c8, DPS(1) DPS(2) DPS(3) DPS(4) DPS(5) DPS(6) DPS(7) DPS(8))

static void ports(int fd) {
    static void (*const f[])(size_t) = {dp_c1, dps_c1, dp_c8, dps_c8};
    static const char *n[] = {"dp_c1", "dps_c1", "dp_c8", "dps_c8"};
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
    for (int v = 0; v < TIMED; ++v) best[v] = 1e18;
    for (int r = 0; r < 5; ++r)
        for (int v = 0; v < TIMED; ++v) {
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
    for (int v = 0; v < TIMED; ++v) printf(" %10.2f", best[v]);
    putchar('\n');
    fflush(stdout);
    free(order), free(lens);
}

/* One L1-resident buffer summed repeatedly: the peak rate. */
static void peak(const uint8_t *data, size_t len, size_t align) {
    size_t calls = (64u << 20) / len;
    double best[COUNT(fns)];
    for (int v = 0; v < TIMED; ++v) best[v] = 0;
    for (int r = 0; r < 7; ++r)
        for (int v = 0; v < TIMED; ++v) {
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
    for (int v = 0; v < TIMED; ++v) printf(" %10.1f", best[v]);
    putchar('\n');
}

int main(void) {
    verify();
    lanes();
    limits();
    ports(cycles_open());
    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1];
    uint8_t *data = guarded(max + 64, NULL);
    for (size_t i = 0; i < max + 64; ++i) data[i] = rnd();
    printf("    len al  set_KB");
    for (int v = 0; v < TIMED; ++v) printf(" %10s", names[v]);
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
