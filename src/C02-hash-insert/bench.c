/* C02: inserting a batch of u64 keys into a linear-probing set, serial vs gather + vpconflictq + scatter. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define AI static inline __attribute__((always_inline))
#define MULT 0x9E3779B97F4A7C15ULL

/* Slot value 0 means empty, so key 0 is not allowed. Inserts return the number of new keys. */
typedef struct { uint64_t *slot; uint64_t mask; int shift; } table;

AI size_t probe(const table *t, uint64_t key, uint64_t i) {
    for (;; i = (i + 1) & t->mask) {
        uint64_t v = t->slot[i];
        if (v == key) return 0;
        if (!v) return t->slot[i] = key, 1;
    }
}

AI __m512i hash8(const table *t, __m512i keys) {
    return _mm512_srl_epi64(_mm512_mullo_epi64(keys, _mm512_set1_epi64(MULT)), _mm_cvtsi32_si128(t->shift));
}

NI size_t scalar(const table *t, const uint64_t *k, size_t n) {
    size_t added = 0;
    for (size_t i = 0; i < n; ++i) added += probe(t, k[i], (k[i] * MULT) >> t->shift);
    return added;
}

/* Vector hash only; the table is touched serially. */
NI size_t vhash(const table *t, const uint64_t *k, size_t n) {
    size_t added = 0, i = 0;
    uint64_t at[8];
    for (; i + 8 <= n; i += 8) {
        _mm512_storeu_si512(at, hash8(t, _mm512_loadu_si512(k + i)));
        for (int j = 0; j < 8; ++j) added += probe(t, k[i + j], at[j]);
    }
    return added + scalar(t, k + i, n - i);
}

AI __m512i load8(const table *t, __m512i idx, const int gather) {
    if (gather) return _mm512_i64gather_epi64(idx, t->slot, 8);
    uint64_t a[8];
    _mm512_storeu_si512(a, idx);
    const uint64_t *s = t->slot;
    return _mm512_set_epi64(s[a[7]], s[a[6]], s[a[5]], s[a[4]], s[a[3]], s[a[2]], s[a[1]], s[a[0]]);
}

AI void store8(const table *t, __mmask8 m, __m512i idx, __m512i keys, const int scatter) {
    if (scatter) {
        _mm512_mask_i64scatter_epi64(t->slot, m, idx, keys, 8);
        return;
    }
    uint64_t a[8], v[8];
    _mm512_storeu_si512(a, idx), _mm512_storeu_si512(v, keys);
    for (unsigned b = m; b; b &= b - 1) t->slot[a[__builtin_ctz(b)]] = v[__builtin_ctz(b)];
}

/* Lanes whose slot is also used by a lower lane. */
AI __mmask8 later_conflict(__m512i idx) {
    return _mm512_test_epi64_mask(_mm512_conflict_epi64(idx), _mm512_set1_epi64(-1));
}

/* One vector round; lanes it cannot finish are probed serially. Without `conflict` the result is
 * only correct when no two keys of a batch share a slot. */
AI size_t one_round(const table *t, const uint64_t *k, size_t n, const int gather, const int scatter,
                    const int conflict) {
    size_t added = 0, i = 0;
    for (; i + 8 <= n; i += 8) {
        __m512i key = _mm512_loadu_si512(k + i), idx = hash8(t, key), v = load8(t, idx, gather);
        __mmask8 hit = _mm512_cmpeq_epi64_mask(v, key);
        __mmask8 win = _mm512_testn_epi64_mask(v, v);
        if (conflict) win &= ~later_conflict(idx);
        store8(t, win, idx, key, scatter);
        added += __builtin_popcount(win);
        unsigned rest = (uint8_t)~(hit | win);
        if (__builtin_expect(rest != 0, 0)) {
            uint64_t at[8];
            _mm512_storeu_si512(at, idx);
            for (; rest; rest &= rest - 1) {
                int j = __builtin_ctz(rest);
                added += probe(t, k[i + j], at[j]);
            }
        }
    }
    return added + scalar(t, k + i, n - i);
}

#define VARIANT(name, g, s, c) \
    NI size_t name(const table *t, const uint64_t *k, size_t n) { return one_round(t, k, n, g, s, c); }
VARIANT(loads_stores, 0, 0, 1)
VARIANT(gather_stores, 1, 0, 1)
VARIANT(loads_scatter, 0, 1, 1)
VARIANT(gather_scatter, 1, 1, 1)
VARIANT(no_conflict, 1, 1, 0)

/* Fully vector: lanes retry until all are finished. */
NI size_t retry(const table *t, const uint64_t *k, size_t n) {
    size_t added = 0, i = 0;
    const __m512i one = _mm512_set1_epi64(1), wrap = _mm512_set1_epi64(t->mask);
    for (; i + 8 <= n; i += 8) {
        __m512i key = _mm512_loadu_si512(k + i), idx = hash8(t, key);
        __mmask8 live = 0xFF;
        do {
            __m512i v = _mm512_mask_i64gather_epi64(_mm512_setzero_si512(), live, idx, t->slot, 8);
            __mmask8 hit = _mm512_mask_cmpeq_epi64_mask(live, v, key);
            __mmask8 empty = _mm512_mask_testn_epi64_mask(live, v, v);
            /* only lanes that want to write may block each other */
            __m512i seen = _mm512_maskz_conflict_epi64(empty, idx);
            __mmask8 win = _mm512_mask_testn_epi64_mask(empty, seen, _mm512_set1_epi64(empty));
            _mm512_mask_i64scatter_epi64(t->slot, win, idx, key, 8);
            added += __builtin_popcount(win);
            __mmask8 occupied = live & ~hit & ~empty;
            idx = _mm512_mask_and_epi64(idx, occupied, _mm512_add_epi64(idx, one), wrap);
            live &= ~(hit | win);
        } while (live);
    }
    return added + scalar(t, k + i, n - i);
}

typedef size_t (*fn)(const table *, const uint64_t *, size_t);
static const fn fns[] = {scalar, vhash, loads_stores, gather_stores, loads_scatter, gather_scatter, retry, no_conflict};
static const char *names[] = {"scalar", "vhash", "ld_st", "ga_st", "ld_sc", "ga_sc", "retry", "nocf"};
#define NF 8
#define NO_CONFLICT 7

/* Correctness. The table and the keys end at inaccessible pages. */

static uint64_t *tmem, *kend;
static unsigned long long cases;

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

/* Table contents must be exactly the distinct keys, each reachable from its home slot. */
static void expect(int bits, const uint64_t *keys, size_t n, int distinct_slots) {
    size_t cap = (size_t)1 << bits;
    static uint64_t want[1 << 16], got[1 << 16];
    memcpy(want, keys, n * 8);
    qsort(want, n, 8, cmp_u64);
    size_t u = 0;
    for (size_t i = 0; i < n; ++i)
        if (!i || want[i] != want[i - 1]) want[u++] = want[i];
    uint64_t *k = kend - n;
    memcpy(k, keys, n * 8);
    for (int v = 0; v < NF; ++v) {
        if (v == NO_CONFLICT && !distinct_slots) continue;
        table t = {tmem + ((1 << 16) - cap), cap - 1, 64 - bits};
        memset(t.slot, 0, cap * 8);
        size_t added = fns[v](&t, k, n), m = 0;
        int ok = added == u;
        for (size_t i = 0; i < cap; ++i)
            if (t.slot[i]) {
                for (size_t j = (t.slot[i] * MULT) >> t.shift; j != i; j = (j + 1) & t.mask)
                    ok &= t.slot[j] != 0;
                got[m++] = t.slot[i];
            }
        qsort(got, m, 8, cmp_u64);
        if (!ok || m != u || memcmp(got, want, u * 8)) {
            printf("FAIL: variant %s, n=%zu, bits=%d\n", names[v], n, bits);
            exit(1);
        }
        ++cases;
    }
}

static uint64_t inverse(uint64_t a) {
    uint64_t x = a;
    for (int i = 0; i < 5; ++i) x *= 2 - a * x;
    return x;
}

/* A non-zero key whose home slot in a 2^bits table is `home`. */
static uint64_t key_at(uint64_t home, int bits) {
    uint64_t k;
    do k = ((home << (64 - bits)) | (rnd() >> bits)) * inverse(MULT);
    while (!k);
    return k;
}

static void verify(void) {
    size_t bytes;
    tmem = (uint64_t *)guarded(8 << 16, &bytes);
    size_t kb;
    uint8_t *kp = guarded(8 << 16, &kb);
    kend = (uint64_t *)(kp + kb);
    static uint64_t k[1 << 16];
    static const uint64_t edges[] = {1, 2, 0x7F, 0x80, 0xFF, 0x7FFFFFFFFFFFFFFFULL, 0x8000000000000000ULL,
                                     0x0101010101010101ULL, 0x7F7F7F7F7F7F7F7FULL, 0x8080808080808080ULL, ~0ULL};

    /* every way of assigning 8 lanes to shared home slots and to shared keys (4140 each) */
    uint8_t part[8] = {0};
    for (;;) {
        static const int homes[] = {0, 100, 1023, 1019, 1}; /* includes wrap-around and neighbors */
        for (int pass = 0; pass < 5; ++pass) {
            uint64_t by[8];
            for (int c = 0; c < 8; ++c) by[c] = key_at((homes[pass] + c) & 1023, 10);
            for (int j = 0; j < 8; ++j) k[j] = by[part[j]];
            expect(10, k, 8, 0); /* same class: same key */
            for (int j = 0; j < 8; ++j) k[j] = key_at((homes[pass] + part[j]) & 1023, 10);
            expect(10, k, 8, 0); /* same class: same home slot, different keys */
        }
        int j = 7;
        for (; j > 0; --j) {
            int max = 0;
            for (int i = 0; i < j; ++i) max = part[i] > max ? part[i] : max;
            if (part[j] <= max) break;
        }
        if (!j) break;
        ++part[j];
        memset(part + j + 1, 0, 7 - j);
    }

    /* every call length to 200, then around larger sizes; load up to 3/4; heavy and light duplication */
    static const size_t big[] = {1023, 1024, 1025, 4095, 4096, 4097};
    for (size_t n = 0; n <= 200 + COUNT(big); ++n) {
        size_t len = n <= 200 ? n : big[n - 201];
        int bits = 3;
        while (((size_t)3 << bits) / 4 < len) ++bits;
        for (int r = 0; r < 20; ++r) {
            for (size_t i = 0; i < len; ++i)
                k[i] = r % 4 == 0 ? edges[rnd() % COUNT(edges)]
                       : r % 4 == 1 && i ? k[rnd() % i]
                       : r % 4 == 2 ? key_at((((size_t)1 << bits) - 3 + rnd() % 6) & (((size_t)1 << bits) - 1), bits)
                                    : rnd() | 1;
            /* the edge keys can outnumber a tiny table */
            expect(r % 4 == 0 && bits < 5 ? 5 : bits, k, len, 0);
        }
        for (size_t i = 0; i < len; ++i) k[i] = key_at(i, bits);
        expect(bits, k, len, 1);
    }
    printf("PASS: table contents match scalar reference on %llu guarded cases\n", cases);
}

/* Speed. NEW: distinct keys. HALF: every key twice on average. PRESENT: all keys already inserted.
 * HOT: 8 keys repeated. SPREAD: no two keys share a home slot, so there is no probing or conflict. */
enum { NEW, HALF, PRESENT, HOT, SPREAD, STREAMS };
static const char *stream_name[] = {"new    ", "half   ", "present", "hot    ", "spread "};
#define REPS 3

static void make_keys(uint64_t *k, size_t n, int stream, int bits) {
    if (stream == SPREAD) {
        size_t cap = (size_t)1 << bits;
        uint32_t *home = malloc(cap * sizeof *home);
        for (size_t i = 0; i < cap; ++i) home[i] = i;
        for (size_t i = 0; i < n; ++i) { /* random sample without replacement: no stride to prefetch */
            size_t j = i + rnd() % (cap - i);
            uint32_t t = home[i];
            home[i] = home[j], home[j] = t;
            k[i] = key_at(home[i], bits);
        }
        free(home);
        return;
    }
    uint64_t hot[8];
    for (int i = 0; i < 8; ++i) hot[i] = rnd() | 1;
    size_t distinct = stream == HALF ? n / 2 + 1 : n;
    for (size_t i = 0; i < n; ++i)
        k[i] = stream == HOT ? hot[rnd() & 7] : i < distinct ? rnd() | 1 : k[rnd() % distinct];
    for (size_t i = n; i > 1; --i) {
        size_t j = rnd() % i;
        uint64_t t = k[i - 1];
        k[i - 1] = k[j], k[j] = t;
    }
}

/* Fills an empty table to `load` quarters with calls of `call` keys (0: mixed 0..256). */
static void run(size_t set, int load, int stream, size_t call, int fd) {
    int bits = __builtin_ctzll(set / 8);
    table t = {(uint64_t *)guarded(set, NULL), set / 8 - 1, 64 - bits};
    size_t n = set / 8 * load / 4, tables = (1u << 19) / n + 1;
    uint64_t *keys = malloc(tables * n * 8);
    uint32_t *lens = malloc((n + 1) * 2 * sizeof *lens);
    for (size_t r = 0; r < tables; ++r) make_keys(keys + r * n, n, stream, bits);
    size_t calls = 0;
    for (size_t left = n; left;) {
        size_t c = call ? call : rnd() % 257;
        c = c < left ? c : left;
        lens[calls++] = c, left -= c;
    }
    double best[NF], miss[NF];
    for (int v = 0; v < NF; ++v) best[v] = miss[v] = 1e18;
    for (int r = 0; r < REPS; ++r)
        for (int v = 0; v < NF; ++v) {
            if (v == NO_CONFLICT && stream != SPREAD) continue;
            double ns = 0;
            uint64_t m = 0;
            for (size_t x = 0; x < tables; ++x) {
                const uint64_t *k = keys + x * n;
                memset(t.slot, 0, set);
                if (stream == PRESENT) scalar(&t, k, n);
                size_t added = 0;
                uint64_t c = counter_read(fd);
                double t0 = now_ns();
                for (size_t i = 0, at = 0; i < calls; at += lens[i++]) added += fns[v](&t, k + at, lens[i]);
                ns += now_ns() - t0;
                m += counter_read(fd) - c;
                __asm__ volatile("" : : "r"(added));
            }
            ns /= tables * n;
            if (ns < best[v]) best[v] = ns;
            if ((double)m / (tables * n) < miss[v]) miss[v] = (double)m / (tables * n);
        }
    char len[24] = "mixed";
    if (call) snprintf(len, sizeof len, "%zu", call);
    printf("%s %d/4 %7s %7zu", stream_name[stream], load, len, set >> 10);
    for (int v = 0; v < NF; ++v)
        if (v == NO_CONFLICT && stream != SPREAD) printf(" %7s", "-");
        else printf(" %7.2f", best[v]);
    for (int v = 0; v < NF; ++v)
        if (fd < 0 || (v == NO_CONFLICT && stream != SPREAD)) printf(" %6s", "-");
        else printf(" %6.3f", miss[v]);
    putchar('\n');
    fflush(stdout);
    size_t page = sysconf(_SC_PAGESIZE);
    munmap((uint8_t *)t.slot - page, set + 2 * page);
    free(keys), free(lens);
}

int main(void) {
    verify();
    int fd = branch_miss_open();
    printf("stream load    call  set_KB");
    for (int v = 0; v < NF; ++v) printf(" %7s", names[v]);
    puts("  (ns/key), then branch misses/key in the same order");
    /* calls of 4096 keys: every stream, load and table size */
    for (int s = 0; s < STREAMS; ++s)
        for (int load = 1; load <= 3; ++load)
            for (size_t si = 0; si < COUNT(BENCH_SETS); ++si) run(BENCH_SETS[si], load, s, 4096, fd);
    /* call length, including the scalar tail: 0 keys would do nothing and is skipped */
    for (size_t li = 0; li <= COUNT(BENCH_LENS); ++li) {
        size_t call = li < COUNT(BENCH_LENS) ? BENCH_LENS[li] : 0;
        if (li < COUNT(BENCH_LENS) && (!call || call == 4096)) continue;
        for (size_t si = 0; si < COUNT(BENCH_SETS); ++si) run(BENCH_SETS[si], 1, NEW, call, fd);
    }
    return 0;
}
