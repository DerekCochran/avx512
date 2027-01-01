/* C05: substring filter tail: masked compare vs compare-then-AND; chained vs independent compares. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define AI static inline __attribute__((always_inline))
#define NONE_FOUND SIZE_MAX

enum { AND, EACH, CHAIN, UNMASKED }; /* tail forms; UNMASKED is the deliberately wrong control */

AI __mmask64 eq(const uint8_t *p, __m512i c) { return _mm512_cmpeq_epi8_mask(_mm512_loadu_si512(p), c); }

AI int same(const uint8_t *h, const uint8_t *needle, size_t n) {
    for (; n > 64; h += 64, needle += 64, n -= 64)
        if (_mm512_cmpneq_epi8_mask(_mm512_loadu_si512(h), _mm512_loadu_si512(needle))) return 0;
    __mmask64 m = _bzhi_u64(~0ULL, n);
    return !_mm512_mask_cmpneq_epi8_mask(m, _mm512_maskz_loadu_epi8(m, h), _mm512_maskz_loadu_epi8(m, needle));
}

/* First occurrence; filters on needle bytes 0, n/2 and n-1. Needs n >= 1. */
AI size_t find(const uint8_t *h, size_t hl, const uint8_t *needle, size_t n, const int chain, const int tail) {
    if (hl < n) return NONE_FOUND;
    size_t starts = hl - n + 1, i = 0, o1 = n / 2, o2 = n - 1;
    __m512i a = _mm512_set1_epi8(needle[0]), b = _mm512_set1_epi8(needle[o1]), c = _mm512_set1_epi8(needle[o2]);
    for (; starts - i >= 64; i += 64) {
        const uint8_t *p = h + i;
        uint64_t m;
        if (chain) {
            __mmask64 k = eq(p, a);
            k = _mm512_mask_cmpeq_epi8_mask(k, _mm512_loadu_si512(p + o1), b);
            m = _mm512_mask_cmpeq_epi8_mask(k, _mm512_loadu_si512(p + o2), c);
        } else
            m = _kand_mask64(_kand_mask64(eq(p, a), eq(p + o1, b)), eq(p + o2, c));
        for (; m; m = _blsr_u64(m))
            if (same(p + _tzcnt_u64(m), needle, n)) return i + _tzcnt_u64(m);
    }
    if (i == starts) return NONE_FOUND;
    const uint8_t *p = h + i;
    __mmask64 valid = _bzhi_u64(~0ULL, starts - i);
    __m512i x = _mm512_maskz_loadu_epi8(valid, p), y = _mm512_maskz_loadu_epi8(valid, p + o1),
            z = _mm512_maskz_loadu_epi8(valid, p + o2);
    uint64_t m;
    if (tail == CHAIN) {
        __mmask64 k = _mm512_mask_cmpeq_epi8_mask(valid, x, a);
        k = _mm512_mask_cmpeq_epi8_mask(k, y, b);
        m = _mm512_mask_cmpeq_epi8_mask(k, z, c);
    } else if (tail == EACH) {
        m = _kand_mask64(_kand_mask64(_mm512_mask_cmpeq_epi8_mask(valid, x, a),
                                      _mm512_mask_cmpeq_epi8_mask(valid, y, b)),
                         _mm512_mask_cmpeq_epi8_mask(valid, z, c));
    } else {
        m = _kand_mask64(_kand_mask64(_mm512_cmpeq_epi8_mask(x, a), _mm512_cmpeq_epi8_mask(y, b)),
                         _mm512_cmpeq_epi8_mask(z, c));
        if (tail == AND) m &= valid;
    }
    for (; m; m = _blsr_u64(m))
        if (same(p + _tzcnt_u64(m), needle, n)) return i + _tzcnt_u64(m);
    return NONE_FOUND;
}

#define VARIANT(name, chain, tail)                                                       \
    NI size_t name(const uint8_t *h, size_t hl, const uint8_t *needle, size_t n) {       \
        return find(h, hl, needle, n, chain, tail);                                      \
    }
VARIANT(ind_and, 0, AND)
VARIANT(ind_each, 0, EACH)
VARIANT(ind_chain, 0, CHAIN)
VARIANT(ch_and, 1, AND)
VARIANT(ch_each, 1, EACH)
VARIANT(ch_chain, 1, CHAIN)
VARIANT(unmasked, 0, UNMASKED)

typedef size_t (*fn)(const uint8_t *, size_t, const uint8_t *, size_t);
static const fn fns[] = {ind_and, ind_each, ind_chain, ch_and, ch_each, ch_chain};
static const char *names[] = {"ind_and", "ind_each", "ind_chain", "ch_and", "ch_each", "ch_chain"};
#define NF ((int)COUNT(fns))

static unsigned long long cases;

static size_t reference(const uint8_t *h, size_t hl, const uint8_t *needle, size_t n) {
    for (size_t i = 0; i + n <= hl; ++i) {
        size_t j = 0;
        while (j < n && h[i + j] == needle[j]) ++j;
        if (j == n) return i;
    }
    return NONE_FOUND;
}

static void expect(const uint8_t *h, size_t hl, const uint8_t *needle, size_t n) {
    size_t want = reference(h, hl, needle, n);
    for (int v = 0; v < NF; ++v)
        if (fns[v](h, hl, needle, n) != want)
            printf("FAIL %s hay %zu needle %zu align %zu\n", names[v], hl, n, (size_t)h & 63), exit(1);
    ++cases;
}

static const uint8_t BYTES[] = {0x00, 0x7F, 0x80, 0xFF};

static void verify(void) {
    size_t usable, nu;
    uint8_t *b = guarded(8192, &usable), *end = b + usable, *nb = guarded(4096, &nu), *nend = nb + nu;
    static const size_t nls[] = {1, 2, 3, 4, 5, 8, 16, 33, 63, 64, 65, 130};

    /* Constant fill: every position matches (several matches), or none. */
    for (int f = 0; f < 4; ++f)
        for (int g = 0; g < 4; ++g) {
            memset(b, BYTES[f], usable);
            for (size_t k = 0; k < COUNT(nls); ++k) {
                size_t n = nls[k];
                uint8_t *needle = nend - n;
                memset(needle, BYTES[g], n);
                for (size_t hl = 0; hl <= 300; ++hl)
                    for (size_t a = 0; a < 64; a += f == g ? 1 : 13) expect(b + a, hl, needle, n), expect(end - hl - a, hl, needle, n);
            }
        }

    /* One planted match at every position, every length (so every tail length), flush with the guard or not. */
    for (size_t k = 0; k < COUNT(nls); ++k) {
        size_t n = nls[k];
        uint8_t *needle = nend - n;
        for (size_t i = 0; i < n; ++i) needle[i] = BYTES[(i + k) % 4];
        for (size_t hl = n; hl <= n + 200; ++hl)
            for (size_t at = 0; at + n <= hl; ++at) {
                uint8_t *h = end - hl - (at % 5 == 4 ? at % 64 : 0);
                memset(h, 'x', hl);
                memcpy(h + at, needle, n);
                expect(h, hl, needle, n);
            }
    }

    /* Random haystacks over a 3-byte alphabet with NUL: dense candidates and repeats. */
    for (int r = 0; r < 300000; ++r) {
        size_t n = 1 + rnd() % (r % 16 ? 6 : 140), hl = rnd() % 400;
        uint8_t *needle = nend - n, *h = end - hl - (r % 2 ? rnd() % 64 : 0);
        for (size_t i = 0; i < n; ++i) needle[i] = BYTES[rnd() % 3];
        for (size_t i = 0; i < hl; ++i) h[i] = BYTES[rnd() % 3];
        expect(h, hl, needle, n);
    }

    /* NUL-tailed needle that the zero-fill would complete at or past the end: must not be found. */
    for (size_t n = 2; n <= 140; ++n) {
        uint8_t *needle = nend - n;
        memset(needle, 0, n);
        needle[0] = 'N';
        for (size_t hl = 1; hl <= 300; ++hl)
            for (size_t back = 1; back < n && back <= hl; ++back) {
                uint8_t *h = end - hl;
                memset(h, 'x', hl);
                h[hl - back] = 'N';
                memset(h + hl - back + 1, 0, back - 1);
                expect(h, hl, needle, n);
            }
    }
    /* All-NUL needle on an all-NUL haystack shorter than it. */
    memset(b, 0, usable);
    for (size_t n = 1; n <= 140; ++n) {
        memset(nend - n, 0, n);
        for (size_t hl = 0; hl <= 300; ++hl) expect(end - hl, hl, nend - n, n);
    }

    /* The three filter bytes (0, n/2, n-1) are NUL, byte 1 is not: at the guard, then with a real
     * occurrence in readable memory straddling or following the end. Neither may be reported. */
    for (size_t n = 4; n <= 140; ++n) {
        uint8_t *needle = nend - n;
        memset(needle, 0, n);
        needle[1] = 'N';
        for (size_t hl = 0; hl <= 300; ++hl) {
            memset(end - hl, 0, hl);
            expect(end - hl, hl, needle, n);
            for (size_t at = hl < n ? 0 : hl - n + 1; at <= hl; at += 1 + (hl - at > 4) * 7) {
                memset(b, 'x', hl);
                memset(b + hl, 0, 512);
                memcpy(b + at, needle, n);
                expect(b, hl, needle, n);
            }
        }
    }
    printf("PASS: 6 variants match scalar reference on %llu guarded cases\n", cases);

    /* Controls: the tail without any mask, bytes after the haystack readable zeros. It goes wrong only
     * if all three filter bytes are NUL; a non-NUL filter byte cannot match the zero-filled load. */
    static const char *kind[] = {"all_nul", "first_byte_not_nul"};
    for (int k = 0; k < 2; ++k) {
        unsigned long long wrong = 0, total = 0;
        uint8_t *needle = nend - 4;
        memset(needle, 0, 4);
        if (k) needle[0] = 'N';
        for (size_t hl = 4; hl <= 300; ++hl, ++total) {
            memset(b, 0, usable);
            memset(b, 'x', hl);
            b[hl - 1] = 'N';
            wrong += unmasked(b, hl, needle, 4) != reference(b, hl, needle, 4);
        }
        printf("control %s %llu of %llu\n", kind[k], wrong, total);
    }
}

/* Candidate-counting loops over whole blocks: `k` byte compares, independent or chained. */
AI uint64_t count(const uint8_t *p, size_t blocks, const int k, const int chain, const int unroll) {
    __m512i c[4] = {_mm512_set1_epi8('n'), _mm512_set1_epi8('e'), _mm512_set1_epi8('e'), _mm512_set1_epi8('d')};
    uint64_t s = 0;
    for (size_t i = 0; i + unroll <= blocks; i += unroll)
#pragma GCC unroll 4
        for (int u = 0; u < unroll; ++u) {
            const uint8_t *q = p + 64 * (i + u);
            __mmask64 m = eq(q, c[0]);
#pragma GCC unroll 4
            for (int j = 1; j < k; ++j)
                m = chain ? _mm512_mask_cmpeq_epi8_mask(m, _mm512_loadu_si512(q + j), c[j])
                          : _kand_mask64(m, eq(q + j, c[j]));
            s += _mm_popcnt_u64(m);
        }
    return s;
}
#define COUNTER(name, k, chain, unroll) \
    NI uint64_t name(const uint8_t *p, size_t blocks) { return count(p, blocks, k, chain, unroll); }
COUNTER(ind3, 3, 0, 1)
COUNTER(ch3, 3, 1, 1)
COUNTER(ind3x4, 3, 0, 4)
COUNTER(ch3x4, 3, 1, 4)
COUNTER(ind4, 4, 0, 1)
COUNTER(ch4, 4, 1, 1)
COUNTER(ind4x4, 4, 0, 4)
COUNTER(ch4x4, 4, 1, 4)

static void counting(const uint8_t *data) {
    static uint64_t (*const f[])(const uint8_t *, size_t) = {ind3, ch3, ind3x4, ch3x4, ind4, ch4, ind4x4, ch4x4};
    puts("count set_KB       ind3        ch3     ind3x4      ch3x4       ind4        ch4     ind4x4      ch4x4  (GB/s)");
    for (size_t si = 0; si < COUNT(BENCH_SETS); ++si) {
        size_t blocks = BENCH_SETS[si] / 64 - 4, calls = (256u << 20) / BENCH_SETS[si];
        double best[COUNT(f)] = {0};
        for (int r = 0; r < 7; ++r)
            for (size_t k = 0; k < COUNT(f); ++k) {
                size_t v = (k + r) % COUNT(f);
                uint64_t s = 0;
                double t0 = now_ns();
                for (size_t i = 0; i < (calls ? calls : 1); ++i) {
                    const uint8_t *p = data;
                    __asm__ volatile("" : "+r"(p));
                    s += f[v](p, blocks);
                }
                double rate = (double)(calls ? calls : 1) * blocks * 64 / (now_ns() - t0);
                __asm__ volatile("" : : "r"(s));
                if (f[v](data, blocks) != f[v & 4](data, blocks)) puts("FAIL count"), exit(1);
                if (rate > best[v]) best[v] = rate;
            }
        printf("count %6zu", BENCH_SETS[si] >> 10);
        for (size_t v = 0; v < COUNT(f); ++v) printf(" %10.1f", best[v]);
        putchar('\n');
    }
}

static int cycles_open(void) {
    struct perf_event_attr a = {.type = PERF_TYPE_HARDWARE, .size = sizeof a,
                                .config = PERF_COUNT_HW_CPU_CYCLES, .exclude_kernel = 1, .exclude_hv = 1};
    return syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
}

/* Register-only loops of 8 byte compares: unmasked, masked by a constant k1, and chained through k2. */
#define U(k) "vpcmpeqb %%zmm0, %%zmm1, %%k" #k "\n\t"
#define M(k) "vpcmpeqb %%zmm0, %%zmm1, %%k" #k "%{%%k1%}\n\t"
#define C "vpcmpeqb %%zmm0, %%zmm1, %%k2%{%%k2%}\n\t"
#define PORTS(name, body)                                                                \
    NI void name(size_t iters) {                                                         \
        __asm__ volatile("vpxorq %%zmm0, %%zmm0, %%zmm0\n\t"                            \
                         "vpxorq %%zmm1, %%zmm1, %%zmm1\n\t"                            \
                         "kxnorq %%k1, %%k1, %%k1\n\t" "kxnorq %%k2, %%k2, %%k2\n\t"    \
                         ".p2align 6\n1:\n\t" body "dec %0\n\t" "jnz 1b\n\t" "vzeroupper" \
                         : "+r"(iters) : : "xmm0", "xmm1", "k1", "k2", "k3", "k4", "k5", "k6", "k7", "cc"); \
    }
PORTS(cmp_free, U(2) U(3) U(4) U(5) U(6) U(7) U(2) U(3))
PORTS(cmp_masked, M(2) M(3) M(4) M(5) M(6) M(7) M(2) M(3))
PORTS(cmp_chain, C C C C C C C C)

static void ports(int fd) {
    static void (*const f[])(size_t) = {cmp_free, cmp_masked, cmp_chain};
    static const char *n[] = {"cmp_free", "cmp_masked", "cmp_chain"};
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

#define NL 8
static const uint8_t NEEDLE[NL] = {'n', 'e', 'e', 'd', 'l', 'e', '!', 0};
static const char *HITS[] = {"absent", "early", "middle", "late"};

/* Best ns per call over haystacks covering `set` bytes in shuffled order. len 0..256 if mixed. */
static void run(uint8_t *data, size_t set, size_t len, int mixed, size_t align, int hit) {
    size_t stride = ((mixed ? 256 : len) + 127) / 64 * 64;
    if (stride > set || (hit && !mixed && len < NL)) return;
    size_t cnt = set / stride, min = (1 << 19) / stride + 64;
    uint32_t *order = malloc((cnt + min) * sizeof *order), *lens = malloc(cnt * sizeof *lens),
             *at = malloc(cnt * sizeof *at);
    size_t m = visit_order(order, cnt, min);
    for (size_t i = 0; i < cnt; ++i) {
        lens[i] = mixed ? rnd() % 257 : len;
        size_t last = lens[i] < NL ? 0 : lens[i] - NL;
        at[i] = hit == 1 ? (last < 8 ? last : rnd() % 8) : hit == 2 ? last / 2 : last;
        if (hit && lens[i] >= NL) memcpy(data + i * stride + align + at[i], NEEDLE, NL);
    }
    double best[COUNT(fns)];
    for (int v = 0; v < NF; ++v) best[v] = 1e18;
    size_t warm = 0;
    for (size_t i = 0; i < m; ++i) warm += fns[0](data + order[i] * stride + align, lens[order[i]], NEEDLE, NL);
    __asm__ volatile("" : : "r"(warm));
    for (int r = 0; r < 5; ++r)
        for (int k = 0; k < NF; ++k) {
            int v = (k + r) % NF;
            size_t s = 0;
            double t0 = now_ns();
            for (size_t i = 0; i < m; ++i)
                s += fns[v](data + order[i] * stride + align, lens[order[i]], NEEDLE, NL);
            double ns = (now_ns() - t0) / m;
            __asm__ volatile("" : : "r"(s));
            if (ns < best[v]) best[v] = ns;
        }
    for (size_t i = 0; i < cnt; ++i)
        if (hit && lens[i] >= NL) memset(data + i * stride + align + at[i], 'x', NL);
    char l[24] = "mixed";
    if (!mixed) snprintf(l, sizeof l, "%zu", len);
    printf("t %-6s %7s %zu %7zu", HITS[hit], l, align, set >> 10);
    for (int v = 0; v < NF; ++v) printf(" %10.2f", best[v]);
    putchar('\n');
    fflush(stdout);
    free(order), free(lens), free(at);
}

int main(void) {
    verify();
    ports(cycles_open());
    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1];
    uint8_t *data = guarded(max + 64, NULL);
    /* 'n', 'e' and 'x' noise: a few filter bytes hit, the full 3-byte filter never does. */
    for (size_t i = 0; i < max + 64; ++i) data[i] = "nexx"[rnd() & 3];
    counting(data);
    printf("t hit       len al  set_KB");
    for (int v = 0; v < NF; ++v) printf(" %10s", names[v]);
    puts("  (ns/call)");
    /* Lengths that are only a tail (starts < 64), then the shared list. */
    static const size_t tails[] = {9, 24, 40, 70};
    for (size_t li = 0; li < COUNT(tails); ++li)
        for (size_t si = 0; si < COUNT(BENCH_SETS); ++si)
            for (int hit = 0; hit < 4; ++hit) run(data, BENCH_SETS[si], tails[li], 0, 0, hit);
    for (size_t li = 0; li <= COUNT(BENCH_LENS); ++li)
        for (size_t si = 0; si < COUNT(BENCH_SETS); ++si)
            for (int hit = 0; hit < 4; ++hit)
                for (size_t align = 0; align < 2; ++align) {
                    if (align && BENCH_SETS[si] > (16 << 10)) continue;
                    if (li < COUNT(BENCH_LENS)) run(data, BENCH_SETS[si], BENCH_LENS[li], 0, align, hit);
                    else run(data, BENCH_SETS[si], 0, 1, align, hit);
                }
    return 0;
}
