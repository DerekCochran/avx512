/* T02: StringZilla's sz_bytesum_skylake_ (T03 defines ICELAKE) vs four vpsadbw accumulators. */
#ifdef ICELAKE
#include <stringzilla/hash/icelake.h>
#define KERNEL sz_bytesum_icelake_
#define KERNEL_NAME "sz_bytesum_icelake_"
#define KERNEL_TARGET __attribute__((target("avx512vnni,avx512vbmi,avx512dq")))
#else
#include <stringzilla/hash/skylake.h>
#define KERNEL sz_bytesum_skylake_
#define KERNEL_NAME "sz_bytesum_skylake_"
#define KERNEL_TARGET
#endif
#include <stringzilla/hash/serial.h>
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define SAD(x) _mm512_sad_epu8(x, _mm512_setzero_si512())
#define ADD(a, b) _mm512_add_epi64(a, b)

NI KERNEL_TARGET uint64_t sz(const uint8_t *p, size_t n) { return KERNEL((sz_cptr_t)p, n); }

/* StringZilla's short paths and aligned head, with four accumulators for everything longer. */
NI uint64_t sz4(const uint8_t *p, size_t n) {
    if (n <= 64) return sz_bytesum_skylake_((sz_cptr_t)p, n);
    size_t head = -(uintptr_t)p & 63;
    __m512i a = SAD(_mm512_maskz_loadu_epi8(sz_u64_mask_until_(head), p));
    __m512i b = _mm512_setzero_si512(), c = b, d = b;
    for (p += head, n -= head; n >= 256; p += 256, n -= 256) {
        a = ADD(a, SAD(_mm512_load_si512(p)));
        b = ADD(b, SAD(_mm512_load_si512(p + 64)));
        c = ADD(c, SAD(_mm512_load_si512(p + 128)));
        d = ADD(d, SAD(_mm512_load_si512(p + 192)));
    }
    for (; n >= 64; p += 64, n -= 64) a = ADD(a, SAD(_mm512_load_si512(p)));
    if (n) a = ADD(a, SAD(_mm512_maskz_loadu_epi8(sz_u64_mask_until_(n), p)));
    return _mm512_reduce_add_epi64(ADD(ADD(a, b), ADD(c, d)));
}

/* C03's sad4: unaligned, no short paths. */
NI uint64_t sad4(const uint8_t *p, size_t n) {
    __m512i a = _mm512_setzero_si512(), b = a, c = a, d = a;
    for (; n >= 256; p += 256, n -= 256) {
        a = ADD(a, SAD(_mm512_loadu_si512(p)));
        b = ADD(b, SAD(_mm512_loadu_si512(p + 64)));
        c = ADD(c, SAD(_mm512_loadu_si512(p + 128)));
        d = ADD(d, SAD(_mm512_loadu_si512(p + 192)));
    }
    for (; n >= 64; p += 64, n -= 64) a = ADD(a, SAD(_mm512_loadu_si512(p)));
    if (n) a = ADD(a, SAD(_mm512_maskz_loadu_epi8(~0ULL >> (64 - n), p)));
    return _mm512_reduce_add_epi64(ADD(ADD(a, b), ADD(c, d)));
}

typedef uint64_t (*fn)(const uint8_t *, size_t);
static const fn fns[] = {sz, sz4, sad4};
#define NF 3

static unsigned long long cases;

static void expect(const uint8_t *p, size_t n) {
    uint64_t want = sz_bytesum_serial_((sz_cptr_t)p, n);
    for (int v = 0; v < NF; ++v)
        if (fns[v](p, n) != want) printf("FAIL: variant %d len %zu align %zu\n", v, n, (size_t)p & 63), exit(1);
    ++cases;
}

static void verify(void) {
    size_t usable;
    uint8_t *b = guarded(3 << 20, &usable), *end = b + usable;
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, -1};
    static const size_t big[] = {4096, 65536, 1 << 20, 2 << 20};
    for (size_t f = 0; f < COUNT(fills); ++f) {
        for (size_t i = 0; i < usable; ++i) b[i] = fills[f] < 0 ? (int)(rnd() & 255) : fills[f];
        for (size_t n = 0; n <= 1200; ++n)
            for (size_t a = 0; a < 64; ++a) expect(b + a, n), expect(end - n - a, n);
        for (size_t s = 0; s < COUNT(big); ++s)
            for (size_t n = big[s] - 200; n <= big[s] + 200; ++n) expect(b + (n & 63), n), expect(end - n, n);
        for (size_t a = 0; a < 64; ++a)
            for (size_t n = (1 << 20) - 1; n <= (1 << 20) + 1; ++n) expect(b + a, n), expect(end - n - a, n);
    }
    printf("PASS: " KERNEL_NAME " and alternatives match sz_bytesum_serial_ on %llu guard-page cases\n", cases);
}

#define MIXED 0xFFFFFFFFu
#define REPS 7

/* Calls in `order` over slots of the working set; returns best ns/call per variant. */
static void time_row(const char *kind, const char *len_name, size_t set, const char *align, const uint8_t *A,
                     const uint32_t *off, const uint32_t *len, const uint32_t *order, size_t calls) {
    double best[NF] = {1e18, 1e18, 1e18};
    for (int r = 0; r < REPS; ++r)
        for (int v = 0; v < NF; ++v) {
            uint64_t sum = 0;
            double t = now_ns();
            for (size_t i = 0; i < calls; ++i) sum += fns[v](A + off[order[i]], len[order[i]]);
            t = (now_ns() - t) / calls;
            __asm__ volatile("" : : "r"(sum));
            if (t < best[v]) best[v] = t;
        }
    printf("%s %s %zu %s %.2f %.2f %.2f\n", kind, len_name, set >> 10, align, best[0], best[1], best[2]);
    fflush(stdout);
}

int main(void) {
    printf("stringzilla: %s\n", SZ_REV);
    verify();

    static const char *aligns[] = {"0", "1", "random"};
    size_t cap = 257 << 20;
    uint8_t *A = guarded(cap, NULL);
    for (size_t i = 0; i < cap; ++i) A[i] = (uint8_t)rnd();
    uint32_t *off = malloc(sizeof *off << 22), *len = malloc(sizeof *len << 22), *order = malloc(sizeof *order << 23);
    puts("kind len set_KB align sz_ns sz4_ns sad4_ns");

    /* peak: one buffer summed repeatedly. */
    static const size_t peaks[] = {128,     256,       512,       1024,      4096,     8192,     16384,     32768,
                                   262144,  524288,    1048575,   1048576,   4 << 20,  16 << 20, 64 << 20,  256 << 20};
    for (size_t li = 0; li < COUNT(peaks); ++li)
        for (int al = 0; al < 2; ++al) {
            size_t n = peaks[li], calls = (256u << 20) / n;
            if (calls < 2) calls = 2;
            if (calls > 1 << 20) calls = 1 << 20;
            off[0] = al, len[0] = n;
            memset(order, 0, calls * sizeof *order);
            char name[16];
            snprintf(name, sizeof name, "%zu", n);
            time_row("peak", name, n, aligns[al], A, off, len, order, calls);
        }

    /* sum: shuffled calls over a working set. */
    for (size_t li = 0; li <= COUNT(BENCH_LENS); ++li)
        for (size_t si = 0; si < COUNT(BENCH_SETS); ++si) {
            size_t max_n = li == COUNT(BENCH_LENS) ? 256 : BENCH_LENS[li];
            size_t slot = (max_n + 191) & ~(size_t)63, cnt = BENCH_SETS[si] / slot;
            if (!cnt) continue;
            size_t min_calls = (64u << 20) / (max_n + 64);
            if (min_calls > 1 << 18) min_calls = 1 << 18;
            for (int al = 0; al < 3; ++al) {
                for (size_t k = 0; k < cnt; ++k) {
                    off[k] = k * slot + (al == 2 ? rnd() % 64 : (size_t)al);
                    len[k] = li == COUNT(BENCH_LENS) ? rnd() % 257 : max_n;
                }
                size_t calls = visit_order(order, cnt, min_calls);
                char name[16] = "mixed";
                if (li != COUNT(BENCH_LENS)) snprintf(name, sizeof name, "%zu", max_n);
                time_row("sum", name, BENCH_SETS[si], aligns[al], A, off, len, order, calls);
            }
        }
    return 0;
}
