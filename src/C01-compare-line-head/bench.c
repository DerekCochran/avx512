/* C01: ordering two buffers, plain loop vs a masked head bounded by both cache lines. */
#include <immintrin.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bench.h"

typedef const uint8_t *P;
#define NI static __attribute__((noinline))
#define DIFF(ne, a, b) do { uint64_t i_ = _tzcnt_u64(ne); return (int)(a)[i_] - (int)(b)[i_]; } while (0)

static inline int body(P a, P b, size_t n) {
    while (n >= 64) {
        uint64_t ne = _mm512_cmpneq_epu8_mask(_mm512_loadu_si512(a), _mm512_loadu_si512(b));
        if (ne) DIFF(ne, a, b);
        a += 64, b += 64, n -= 64;
    }
    if (n) {
        __mmask64 m = _bzhi_u64(~0ULL, n);
        uint64_t ne = _mm512_mask_cmpneq_epu8_mask(m, _mm512_maskz_loadu_epi8(m, a), _mm512_maskz_loadu_epi8(m, b));
        if (ne) DIFF(ne, a, b);
    }
    return 0;
}

NI int plain(P a, P b, size_t n) { return body(a, b, n); }

NI int linehead(P a, P b, size_t n) {
    size_t ha = 64 - ((uintptr_t)a & 63), hb = 64 - ((uintptr_t)b & 63);
    size_t h = ha < hb ? ha : hb;
    h = h < n ? h : n;
    __mmask64 m = _bzhi_u64(~0ULL, h);
    uint64_t ne = _mm512_cmpneq_epu8_mask(_mm512_maskz_loadu_epi8(m, a), _mm512_maskz_loadu_epi8(m, b));
    if (ne) DIFF(ne, a, b);
    return body(a + h, b + h, n - h);
}

typedef int (*fn)(P, P, size_t);
static const fn fns[] = {plain, linehead};
#define NF 2

/* Correctness. Every buffer sits between two inaccessible pages. */

static uint8_t *ga, *gb;
static size_t usable;
static unsigned long long cases;

static int sgn(int x) { return (x > 0) - (x < 0); }

static void expect(P a, P b, size_t n) {
    int want = 0;
    for (size_t i = 0; i < n; ++i)
        if (a[i] != b[i]) { want = a[i] < b[i] ? -1 : 1; break; }
    for (int v = 0; v < NF; ++v)
        if (sgn(fns[v](a, b, n)) != want) {
            printf("FAIL: variant %d, n=%zu, a&63=%zu, b&63=%zu, want %d\n", v, n, (size_t)((uintptr_t)a & 63),
                   (size_t)((uintptr_t)b & 63), want);
            exit(1);
        }
    ++cases;
}

/* `off` bytes away from the leading or the trailing guard page. */
static uint8_t *place(uint8_t *base, size_t n, size_t off, int at_end) {
    return at_end ? base + usable - n - off : base + off;
}

static uint8_t edge_byte(void) {
    static const uint8_t edges[] = {0x00, 0x01, 0x7F, 0x80, 0xFE, 0xFF};
    return rnd() & 1 ? edges[rnd() % COUNT(edges)] : (uint8_t)rnd();
}

/* Differ at p, and at a later q with the opposite order, then restore. */
static void mismatch_at(uint8_t *a, uint8_t *b, size_t n, size_t p) {
    uint8_t ap = a[p], bp = b[p];
    uint8_t x = edge_byte(), y = edge_byte();
    if (x == y) y = x ^ 0x80;
    a[p] = x, b[p] = y;
    expect(a, b, n);
    if (p + 1 < n) {
        size_t q = rnd() & 1 ? p + 1 : p + 1 + rnd() % (n - p - 1);
        uint8_t aq = a[q], bq = b[q];
        a[q] = x < y ? 0xFF : 0x00, b[q] = x < y ? 0x00 : 0xFF;
        expect(a, b, n);
        a[q] = aq, b[q] = bq;
    }
    a[p] = ap, b[p] = bp;
}

static void fill_pair(uint8_t *a, uint8_t *b, size_t n) {
    for (size_t i = 0; i < n; ++i) a[i] = b[i] = edge_byte();
}

static void verify(void) {
    ga = guarded(1 << 17, &usable), gb = guarded(1 << 17, NULL);

    /* every length to 200 at all 64x64 alignments, against either guard */
    for (size_t n = 0; n <= 200; ++n)
        for (size_t oa = 0; oa < 64; ++oa)
            for (size_t ob = 0; ob < 64; ++ob) {
                uint8_t *a = place(ga, n, oa, rnd() & 1), *b = place(gb, n, ob, rnd() & 1);
                fill_pair(a, b, n);
                expect(a, b, n);
                if (n) mismatch_at(a, b, n, 0), mismatch_at(a, b, n, n - 1), mismatch_at(a, b, n, rnd() % n);
            }

    /* every mismatch position: flush against each guard combination, plus random offsets */
    static const size_t big[] = {1023, 1024, 1025, 4095, 4096, 4097, 65535, 65536, 65537};
    for (size_t k = 0; k <= 520 + COUNT(big); ++k) {
        size_t n = k <= 520 ? k : big[k - 521];
        for (int place_id = 0; place_id < 8; ++place_id) {
            size_t oa = place_id < 4 ? 0 : rnd() % 64, ob = place_id < 4 ? 0 : rnd() % 64;
            uint8_t *a = place(ga, n, oa, place_id & 1), *b = place(gb, n, ob, (place_id >> 1) & 1);
            fill_pair(a, b, n);
            expect(a, b, n);
            if (n <= 520) {
                for (size_t p = 0; p < n; ++p) mismatch_at(a, b, n, p);
            } else { /* around every 64-byte step from either end */
                for (size_t s = 0; s < n; s += 64)
                    for (size_t d = 0; d < 3; ++d) {
                        if (s + d < n) mismatch_at(a, b, n, s + d);
                        if (s + d < n) mismatch_at(a, b, n, n - 1 - s - d);
                    }
            }
        }
    }
    printf("PASS: sign matches scalar reference on %llu guard-page cases\n", cases);
}

/* Speed. Alignment modes run identical code; only the pointers change. */
enum { ALIGNED, FIXED56, RANDOM, MODES };
static const char *mode_name[] = {"aligned", "fixed56", "random "};
enum { FIRST, MID, LAST, EQUAL, WHERE };
static const char *where_name[] = {"first", "mid  ", "last ", "equal"};
#define MIXED COUNT(BENCH_LENS) /* extra length class: 0..256, chosen per pair */
#define REPS 5

int main(void) {
    verify();

    size_t cap = BENCH_SETS[COUNT(BENCH_SETS) - 1] / 2;
    uint8_t *A = guarded(cap, NULL), *B = guarded(cap, NULL);
    uint32_t *oa = malloc(sizeof *oa << 21), *ob = malloc(sizeof *ob << 21), *len = malloc(sizeof *len << 21);
    uint32_t *order = malloc(sizeof *order << 22);
    int fd = branch_miss_open();
    puts("case   len     set_KB align    plain_ns linehead_ns plain_miss linehead_miss");

    for (int where = 0; where < WHERE; ++where)
        for (size_t li = 0; li <= MIXED; ++li)
            for (size_t si = 0; si < COUNT(BENCH_SETS); ++si) {
                size_t max_n = li == MIXED ? 256 : BENCH_LENS[li];
                size_t slot = (max_n + 191) & ~(size_t)63, cnt = BENCH_SETS[si] / 2 / slot;
                if (!cnt || (!max_n && where != EQUAL)) continue;
                size_t min_calls = (64u << 20) / (max_n + 64);
                if (min_calls > 1 << 18) min_calls = 1 << 18;
                for (int mode = 0; mode < MODES; ++mode) {
                    memset(A, 'a', cnt * slot), memset(B, 'a', cnt * slot);
                    for (size_t k = 0; k < cnt; ++k) {
                        size_t x = mode == ALIGNED ? 0 : mode == FIXED56 ? 56 : rnd() % 64;
                        size_t y = mode == ALIGNED ? 0 : mode == FIXED56 ? 56 : rnd() % 64;
                        size_t n = li == MIXED ? rnd() % 257 : max_n;
                        oa[k] = k * slot + x, ob[k] = k * slot + y, len[k] = n;
                        if (where == EQUAL || !n) continue;
                        size_t near = n < 16 ? n : 16;
                        size_t at = where == FIRST ? rnd() % near
                                    : where == LAST ? n - 1 - rnd() % near
                                                    : n / 4 + rnd() % (n / 2 + 1);
                        B[ob[k] + (at < n ? at : n - 1)] = 'b';
                    }
                    size_t calls = visit_order(order, cnt, min_calls);
                    double best[NF] = {1e18, 1e18}, miss[NF] = {1e18, 1e18};
                    for (int r = 0; r < REPS; ++r)
                        for (int v = 0; v < NF; ++v) {
                            long sum = 0;
                            uint64_t c = counter_read(fd);
                            double t = now_ns();
                            for (size_t i = 0; i < calls; ++i) {
                                size_t k = order[i];
                                sum += fns[v](A + oa[k], B + ob[k], len[k]);
                            }
                            t = (now_ns() - t) / calls;
                            double m = (double)(counter_read(fd) - c) / calls;
                            __asm__ volatile("" : : "r"(sum));
                            if (t < best[v]) best[v] = t;
                            if (m < miss[v]) miss[v] = m;
                        }
                    char name[16] = "mixed";
                    if (li != MIXED) snprintf(name, sizeof name, "%zu", max_n);
                    printf("%s %7s %7zu %s %10.2f %11.2f", where_name[where], name, BENCH_SETS[si] >> 10,
                           mode_name[mode], best[0], best[1]);
                    if (fd >= 0) printf(" %10.3f %13.3f\n", miss[0], miss[1]);
                    else printf(" %10s %13s\n", "-", "-");
                    fflush(stdout);
                }
            }
    return 0;
}
