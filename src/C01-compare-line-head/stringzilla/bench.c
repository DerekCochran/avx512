/* T01: StringZilla's sz_order_skylake_ vs the same kernel without its line-bounded head. */
#include <stringzilla/compare/skylake.h>
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
typedef const uint8_t *P;

NI int szhead(P a, size_t an, P b, size_t bn) { return sz_order_skylake_((sz_cptr_t)a, an, (sz_cptr_t)b, bn); }

/* sz_order_skylake_ with the head block removed. */
NI int plain(P a, size_t an, P b, size_t bn) {
    while ((an >= 64) & (bn >= 64)) {
        uint64_t ne = _mm512_cmpneq_epi8_mask(_mm512_loadu_si512(a), _mm512_loadu_si512(b));
        if (ne) {
            unsigned long long i = _tzcnt_u64(ne);
            return sz_order_scalars_(a[i], b[i]);
        }
        a += 64, b += 64, an -= 64, bn -= 64;
    }
    if (an | bn) {
        __mmask64 am = sz_u64_clamp_mask_until_(an), bm = sz_u64_clamp_mask_until_(bn);
        uint64_t ne = _mm512_mask_cmpneq_epi8_mask(am & bm, _mm512_maskz_loadu_epi8(am, a),
                                                   _mm512_maskz_loadu_epi8(bm, b));
        if (ne) {
            unsigned long long i = _tzcnt_u64(ne);
            return sz_order_scalars_(a[i], b[i]);
        }
        return sz_order_scalars_(an, bn);
    }
    return sz_equal_k;
}

typedef int (*fn)(P, size_t, P, size_t);
static const fn fns[] = {szhead, plain};
#define NF 2

static uint8_t *ga, *gb;
static size_t usable;
static unsigned long long cases;

static void expect(P a, size_t an, P b, size_t bn) {
    int want = sz_order_serial_((sz_cptr_t)a, an, (sz_cptr_t)b, bn);
    for (int v = 0; v < NF; ++v)
        if (fns[v](a, an, b, bn) != want) {
            printf("FAIL: variant %d, an=%zu bn=%zu a&63=%zu b&63=%zu want %d\n", v, an, bn,
                   (size_t)((uintptr_t)a & 63), (size_t)((uintptr_t)b & 63), want);
            exit(1);
        }
    ++cases;
}

static uint8_t edge_byte(void) {
    static const uint8_t edges[] = {0x00, 0x01, 0x7F, 0x80, 0xFE, 0xFF};
    return rnd() & 1 ? edges[rnd() % COUNT(edges)] : (uint8_t)rnd();
}

/* `at_end` places the buffer `off` bytes before the trailing guard page. */
static uint8_t *place(uint8_t *base, size_t n, size_t off, int at_end) {
    return at_end ? base + usable - n - off : base + off;
}

/* Equal common prefix, then mismatches at p (and an opposite one later). */
static void check_pair(size_t an, size_t bn, size_t oa, size_t ob, int ea, int eb, int all_positions) {
    uint8_t *a = place(ga, an, oa, ea), *b = place(gb, bn, ob, eb);
    size_t n = an < bn ? an : bn;
    for (size_t i = 0; i < an; ++i) a[i] = edge_byte();
    for (size_t i = 0; i < bn; ++i) b[i] = i < n ? a[i] : edge_byte();
    expect(a, an, b, bn);
    size_t count = all_positions ? n : n ? 3 : 0;
    for (size_t k = 0; k < count; ++k) {
        size_t p = all_positions ? k : k == 0 ? 0 : k == 1 ? n - 1 : rnd() % n;
        uint8_t ap = a[p], bp = b[p], x = edge_byte(), y = edge_byte();
        if (x == y) y = x ^ 0x80;
        a[p] = x, b[p] = y;
        expect(a, an, b, bn);
        if (p + 1 < n) {
            size_t q = p + 1 + rnd() % (n - p - 1);
            uint8_t aq = a[q], bq = b[q];
            a[q] = x < y ? 0xFF : 0x00, b[q] = x < y ? 0x00 : 0xFF;
            expect(a, an, b, bn);
            a[q] = aq, b[q] = bq;
        }
        a[p] = ap, b[p] = bp;
    }
}

static void verify(void) {
    ga = guarded(1 << 17, &usable), gb = guarded(1 << 17, NULL);
    for (size_t n = 0; n <= 200; ++n)
        for (size_t oa = 0; oa < 64; ++oa)
            for (size_t ob = 0; ob < 64; ++ob) {
                check_pair(n, n, oa, ob, rnd() & 1, rnd() & 1, 0);
                check_pair(n, rnd() % 201, oa, ob, rnd() & 1, rnd() & 1, 0);
            }
    static const size_t big[] = {1023, 1024, 1025, 4095, 4096, 4097, 65535, 65536, 65537};
    for (size_t k = 0; k <= 400 + COUNT(big); ++k) {
        size_t n = k <= 400 ? k : big[k - 401];
        for (int id = 0; id < 8; ++id) {
            size_t oa = id < 4 ? 0 : rnd() % 64, ob = id < 4 ? 0 : rnd() % 64;
            check_pair(n, n, oa, ob, id & 1, (id >> 1) & 1, n <= 400);
            check_pair(n, n + 1 + rnd() % 130, oa, ob, id & 1, (id >> 1) & 1, 0);
            check_pair(n + 1 + rnd() % 130, n, oa, ob, id & 1, (id >> 1) & 1, 0);
        }
    }
    printf("PASS: sz_order_skylake_ and plain match sz_order_serial_ on %llu guard-page cases\n", cases);
}

enum { ALIGNED, FIXED56, RANDOM, MODES };
static const char *mode_name[] = {"aligned", "fixed56", "random"};
/* PREFIX: no mismatch, b is 1..8 bytes longer. */
enum { FIRST, MID, LAST, EQUAL, PREFIX, WHERE };
static const char *where_name[] = {"first", "mid", "last", "equal", "prefix"};
#define MIXED COUNT(BENCH_LENS) /* 0..256, chosen per pair */
#define REPS 5

int main(void) {
    printf("stringzilla: %s\n", SZ_REV);
    verify();

    size_t cap = BENCH_SETS[COUNT(BENCH_SETS) - 1] / 2;
    uint8_t *A = guarded(cap, NULL), *B = guarded(cap, NULL);
    uint32_t *oa = malloc(sizeof *oa << 21), *ob = malloc(sizeof *ob << 21), *la = malloc(sizeof *la << 21),
             *lb = malloc(sizeof *lb << 21);
    uint32_t *order = malloc(sizeof *order << 22);
    int fd = branch_miss_open();
    puts("case len set_KB align sz_ns plain_ns sz_miss plain_miss");

    for (int where = 0; where < WHERE; ++where)
        for (size_t li = 0; li <= MIXED; ++li)
            for (size_t si = 0; si < COUNT(BENCH_SETS); ++si) {
                size_t max_n = li == MIXED ? 256 : BENCH_LENS[li];
                size_t slot = (max_n + 191) & ~(size_t)63, cnt = BENCH_SETS[si] / 2 / slot;
                if (!cnt || (!max_n && where != EQUAL && where != PREFIX)) continue;
                size_t min_calls = (64u << 20) / (max_n + 64);
                if (min_calls > 1 << 18) min_calls = 1 << 18;
                for (int mode = 0; mode < MODES; ++mode) {
                    memset(A, 'a', cnt * slot), memset(B, 'a', cnt * slot);
                    for (size_t k = 0; k < cnt; ++k) {
                        size_t x = mode == ALIGNED ? 0 : mode == FIXED56 ? 56 : rnd() % 64;
                        size_t y = mode == ALIGNED ? 0 : mode == FIXED56 ? 56 : rnd() % 64;
                        size_t n = li == MIXED ? rnd() % 257 : max_n;
                        oa[k] = k * slot + x, ob[k] = k * slot + y, la[k] = n, lb[k] = n;
                        if (where == PREFIX) lb[k] = n + 1 + rnd() % 8;
                        if (where == EQUAL || where == PREFIX || !n) continue;
                        size_t near = n < 16 ? n : 16;
                        size_t at = where == FIRST  ? rnd() % near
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
                                sum += fns[v](A + oa[k], la[k], B + ob[k], lb[k]);
                            }
                            t = (now_ns() - t) / calls;
                            double m = (double)(counter_read(fd) - c) / calls;
                            __asm__ volatile("" : : "r"(sum));
                            if (t < best[v]) best[v] = t;
                            if (m < miss[v]) miss[v] = m;
                        }
                    char name[16] = "mixed";
                    if (li != MIXED) snprintf(name, sizeof name, "%zu", max_n);
                    printf("%s %s %zu %s %.2f %.2f %.3f %.3f\n", where_name[where], name, BENCH_SETS[si] >> 10,
                           mode_name[mode], best[0], best[1], fd >= 0 ? miss[0] : -1, fd >= 0 ? miss[1] : -1);
                    fflush(stdout);
                }
            }
    return 0;
}
