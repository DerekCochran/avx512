/* C07: reverse byte search (rfind, rfind-all) and the per-call setup cost of restarted byte-set finds. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noipa))
#define AI static inline __attribute__((always_inline))
#define NONE ((size_t)-1)

AI unsigned top(uint64_t m) { return 63 - _lzcnt_u64(m); }
AI __mmask64 eq(const uint8_t *p, __m512i c) { return _mm512_cmpeq_epi8_mask(_mm512_loadu_si512(p), c); }
AI __mmask64 eq_part(const uint8_t *p, size_t n, __m512i c) {
    __mmask64 k = _bzhi_u64(~0ULL, n);
    return _mm512_mask_cmpeq_epi8_mask(k, _mm512_maskz_loadu_epi8(k, p), c);
}

/* ---- single byte, forward and reverse ---- */

AI size_t fwd_from(const uint8_t *p, size_t i, size_t n, __m512i c) {
    for (; n - i >= 64; i += 64) {
        uint64_t m = eq(p + i, c);
        if (m) return i + _tzcnt_u64(m);
    }
    if (i < n) {
        uint64_t m = eq_part(p + i, n - i, c);
        if (m) return i + _tzcnt_u64(m);
    }
    return NONE;
}

AI size_t rev_from(const uint8_t *p, size_t n, __m512i c) {
    while (n >= 64) {
        n -= 64;
        uint64_t m = eq(p + n, c);
        if (m) return n + top(m);
    }
    if (n) {
        uint64_t m = eq_part(p, n, c);
        if (m) return top(m);
    }
    return NONE;
}

NI size_t fwd1(const uint8_t *p, size_t n, uint8_t x) { return fwd_from(p, 0, n, _mm512_set1_epi8(x)); }
NI size_t rev1(const uint8_t *p, size_t n, uint8_t x) { return rev_from(p, n, _mm512_set1_epi8(x)); }

AI size_t fwd4_body(const uint8_t *p, size_t i, size_t n, __m512i c) {
    for (; n - i >= 256; i += 256) {
        uint64_t a = eq(p + i, c), b = eq(p + i + 64, c), d = eq(p + i + 128, c), e = eq(p + i + 192, c);
        if (a | b | d | e) {
            if (a) return i + _tzcnt_u64(a);
            if (b) return i + 64 + _tzcnt_u64(b);
            if (d) return i + 128 + _tzcnt_u64(d);
            return i + 192 + _tzcnt_u64(e);
        }
    }
    return fwd_from(p, i, n, c);
}

AI size_t rev4_body(const uint8_t *p, size_t n, __m512i c, int prefetch) {
    while (n >= 256) {
        n -= 256;
        if (prefetch)
            for (int j = 0; j < 4; ++j) _mm_prefetch((const char *)((uintptr_t)p + n - 4096 + 64 * j), _MM_HINT_T0);
        uint64_t a = eq(p + n + 192, c), b = eq(p + n + 128, c), d = eq(p + n + 64, c), e = eq(p + n, c);
        if (a | b | d | e) {
            if (a) return n + 192 + top(a);
            if (b) return n + 128 + top(b);
            if (d) return n + 64 + top(d);
            return n + top(e);
        }
    }
    return rev_from(p, n, c);
}

NI size_t fwd4(const uint8_t *p, size_t n, uint8_t x) { return fwd4_body(p, 0, n, _mm512_set1_epi8(x)); }
NI size_t rev4(const uint8_t *p, size_t n, uint8_t x) { return rev4_body(p, n, _mm512_set1_epi8(x), 0); }
NI size_t rev4pf(const uint8_t *p, size_t n, uint8_t x) { return rev4_body(p, n, _mm512_set1_epi8(x), 1); }

/* One unaligned load at the starting end, then aligned loads (overlap is harmless for find-first). */
NI size_t fwd4al(const uint8_t *p, size_t n, uint8_t x) {
    __m512i c = _mm512_set1_epi8(x);
    if (n < 64) return fwd_from(p, 0, n, c);
    uint64_t m = eq(p, c);
    if (m) return _tzcnt_u64(m);
    return fwd4_body(p, 64 - ((uintptr_t)p & 63), n, c);
}

NI size_t rev4al(const uint8_t *p, size_t n, uint8_t x) {
    __m512i c = _mm512_set1_epi8(x);
    if (n < 64) return rev_from(p, n, c);
    uint64_t m = eq(p + n - 64, c);
    if (m) return n - 64 + top(m);
    return rev4_body(p, n - ((uintptr_t)(p + n) & 63), c, 0);
}

typedef size_t (*find_fn)(const uint8_t *, size_t, uint8_t);
static const find_fn finds[] = {fwd1, rev1, fwd4, rev4, fwd4al, rev4al, rev4pf};
static const char *find_names[] = {"fwd1", "rev1", "fwd4", "rev4", "fwd4al", "rev4al", "rev4pf"};
#define NFIND ((int)COUNT(finds))
static const int is_rev[] = {0, 1, 0, 1, 0, 1, 1};

/* ---- find-all of one byte: positions go to a ring ---- */

#define RING 4096
static uint32_t ring[RING];
#define EMIT(pos) ring[k++ & (RING - 1)] = (pos)

/* Reverse drain: `clear` removes bit `b`, the top one. */
#define REV_DRAIN(name, clear)                                                                     \
    NI size_t name(const uint8_t *p, size_t n, uint8_t x) {                                        \
        __m512i c = _mm512_set1_epi8(x);                                                           \
        size_t k = 0;                                                                              \
        while (n) {                                                                                \
            size_t len = n >= 64 ? 64 : n;                                                         \
            n -= len;                                                                              \
            for (uint64_t m = len == 64 ? eq(p + n, c) : eq_part(p + n, len, c); m;) {             \
                unsigned b = top(m);                                                               \
                EMIT(n + b);                                                                       \
                clear;                                                                             \
            }                                                                                      \
        }                                                                                          \
        return k;                                                                                  \
    }
REV_DRAIN(all_bzhi, m = _bzhi_u64(m, b))
REV_DRAIN(all_xor, m ^= 1ULL << b)

NI size_t all_fwd(const uint8_t *p, size_t n, uint8_t x) {
    __m512i c = _mm512_set1_epi8(x);
    size_t k = 0;
    for (size_t i = 0; i < n; i += 64)
        for (uint64_t m = n - i >= 64 ? eq(p + i, c) : eq_part(p + i, n - i, c); m; m = _blsr_u64(m))
            EMIT(i + _tzcnt_u64(m));
    return k;
}

/* Reverse the 64 bytes in a register, so mask bit 0 is the highest address and blsr drains it. */
NI size_t all_flip(const uint8_t *p, size_t n, uint8_t x) {
    __m512i c = _mm512_set1_epi8(x);
    __m512i flip = _mm512_set_epi64(0x0001020304050607, 0x08090A0B0C0D0E0F, 0x1011121314151617, 0x18191A1B1C1D1E1F,
                                    0x2021222324252627, 0x28292A2B2C2D2E2F, 0x3031323334353637, 0x38393A3B3C3D3E3F);
    size_t k = 0;
    while (n) {
        size_t len = n >= 64 ? 64 : n;
        n -= len;
        __mmask64 valid = _bzhi_u64(~0ULL, len);
        __m512i v = _mm512_permutexvar_epi8(flip, _mm512_maskz_loadu_epi8(valid, p + n));
        /* lane t holds byte 63 - t, so the valid lanes are the top `len` */
        for (uint64_t m = _mm512_mask_cmpeq_epi8_mask(~0ULL << (64 - len), v, c); m; m = _blsr_u64(m))
            EMIT(n + 63 - _tzcnt_u64(m));
    }
    return k;
}

NI size_t all_restart(const uint8_t *p, size_t n, uint8_t x) {
    size_t k = 0;
    for (size_t at; (at = rev1(p, n, x)) != NONE; n = at) EMIT(at);
    return k;
}

static const find_fn alls[] = {all_fwd, all_bzhi, all_xor, all_restart, all_flip};
static const char *all_names[] = {"fwd_drain", "rev_bzhi", "rev_xor", "rev_restart", "rev_flip"};
#define NALL ((int)COUNT(alls))

/* ---- byte sets ---- */

typedef struct { uint8_t bitmap[32], list[8]; int count; } set_t;
typedef struct { __m512i even, odd; } nib_t;
typedef struct { __m512i set; } bm_t;

AI nib_t nib_make(const uint8_t *bitmap) {
    __m256i f = _mm256_loadu_si256((const __m256i *)bitmap);
    nib_t r;
    r.even = _mm512_broadcast_i32x4(_mm256_castsi256_si128(_mm256_maskz_compress_epi8(0x55555555, f)));
    r.odd = _mm512_broadcast_i32x4(_mm256_castsi256_si128(_mm256_maskz_compress_epi8(0xAAAAAAAA, f)));
    return r;
}
AI bm_t bm_make(const uint8_t *bitmap) {
    return (bm_t){_mm512_broadcast_i64x4(_mm256_loadu_si256((const __m256i *)bitmap))};
}

AI __mmask64 nib_test(const nib_t *f, __m512i x, __mmask64 k) {
    __m512i bits = _mm512_set1_epi64(0x8040201008040201);
    __m512i lo = _mm512_and_si512(x, _mm512_set1_epi8(15));
    __m512i hi = _mm512_and_si512(_mm512_srli_epi16(x, 4), _mm512_set1_epi8(15));
    __m512i row = _mm512_mask_blend_epi8(_mm512_cmplt_epi8_mask(lo, _mm512_set1_epi8(8)),
                                         _mm512_shuffle_epi8(f->odd, hi), _mm512_shuffle_epi8(f->even, hi));
    return _mm512_mask_test_epi8_mask(k, row, _mm512_shuffle_epi8(bits, lo));
}
AI __mmask64 bm_test(const bm_t *f, __m512i x, __mmask64 k) {
    __m512i row = _mm512_permutexvar_epi8(_mm512_srli_epi16(x, 3), f->set);
    __m512i bit = _mm512_permutexvar_epi8(x, _mm512_set1_epi64(0x8040201008040201));
    return _mm512_mask_test_epi8_mask(k, row, bit);
}

#define FIND_SET(name, type, test)                                                                 \
    AI size_t name(const uint8_t *p, size_t n, const type *f) {                                    \
        size_t i = 0;                                                                              \
        for (; n - i >= 64; i += 64) {                                                             \
            uint64_t m = test(f, _mm512_loadu_si512(p + i), ~0ULL);                                \
            if (m) return i + _tzcnt_u64(m);                                                       \
        }                                                                                          \
        if (i < n) {                                                                               \
            __mmask64 k = _bzhi_u64(~0ULL, n - i);                                                 \
            uint64_t m = test(f, _mm512_maskz_loadu_epi8(k, p + i), k);                            \
            if (m) return i + _tzcnt_u64(m);                                                       \
        }                                                                                          \
        return NONE;                                                                               \
    }
FIND_SET(nib_find, nib_t, nib_test)
FIND_SET(bm_find, bm_t, bm_test)

/* The opaque calls a find-first API would make: prepared filter from the caller, or built per call. */
NI size_t nib_prepared(const uint8_t *p, size_t n, const void *f) { return nib_find(p, n, f); }
NI size_t nib_rebuild(const uint8_t *p, size_t n, const void *s) {
    nib_t f = nib_make(((const set_t *)s)->bitmap);
    return nib_find(p, n, &f);
}
NI size_t bm_prepared(const uint8_t *p, size_t n, const void *f) { return bm_find(p, n, f); }
NI size_t bm_rebuild(const uint8_t *p, size_t n, const void *s) {
    bm_t f = bm_make(((const set_t *)s)->bitmap);
    return bm_find(p, n, &f);
}
/* Caller passes a list of bytes: the 256-bit bitmap is built on every call. */
NI size_t list_rebuild(const uint8_t *p, size_t n, const void *s) {
    const set_t *set = s;
    uint8_t bitmap[32] = {0};
    for (int i = 0; i < set->count; ++i) bitmap[set->list[i] >> 3] |= 1 << (set->list[i] & 7);
    bm_t f = bm_make(bitmap);
    return bm_find(p, n, &f);
}

#define RESTART(name, call, arg)                                                                   \
    NI size_t name(const uint8_t *p, size_t n, const set_t *s, const nib_t *nf, const bm_t *bf) {  \
        (void)s, (void)nf, (void)bf;                                                               \
        size_t k = 0, from = 0, at;                                                                \
        while ((at = call(p + from, n - from, arg)) != NONE) EMIT(from + at), from += at + 1;      \
        return k;                                                                                  \
    }
RESTART(r_nib_rebuild, nib_rebuild, s)
RESTART(r_nib_prepared, nib_prepared, nf)
RESTART(r_bm_rebuild, bm_rebuild, s)
RESTART(r_bm_prepared, bm_prepared, bf)
RESTART(r_list_rebuild, list_rebuild, s)
RESTART(r_bm_inline, bm_find, bf) /* inlined, filter stays in a register */

#define DRAIN_SET(name, type, test, arg)                                                           \
    NI size_t name(const uint8_t *p, size_t n, const set_t *s, const nib_t *nf, const bm_t *bf) {  \
        (void)s, (void)nf, (void)bf;                                                               \
        const type f = *arg;                                                                       \
        size_t k = 0;                                                                              \
        for (size_t i = 0; i < n; i += 64) {                                                       \
            __mmask64 v = n - i >= 64 ? ~0ULL : _bzhi_u64(~0ULL, n - i);                           \
            for (uint64_t m = test(&f, _mm512_maskz_loadu_epi8(v, p + i), v); m; m = _blsr_u64(m)) \
                EMIT(i + _tzcnt_u64(m));                                                           \
        }                                                                                          \
        return k;                                                                                  \
    }
DRAIN_SET(d_bm, bm_t, bm_test, bf)
DRAIN_SET(d_nib, nib_t, nib_test, nf)

typedef size_t (*set_fn)(const uint8_t *, size_t, const set_t *, const nib_t *, const bm_t *);
static const set_fn sets_fns[] = {r_nib_rebuild, r_nib_prepared, r_bm_rebuild, r_bm_prepared,
                                  r_list_rebuild, r_bm_inline, d_nib, d_bm};
static const char *set_names[] = {"nib_rebuild", "nib_prepared", "bm_rebuild", "bm_prepared",
                                  "list_rebuild", "bm_inline", "drain_nib", "drain_bm"};
#define NSET ((int)COUNT(sets_fns))

/* ---- correctness ---- */

static unsigned long long cases;

static void expect_find(const uint8_t *p, size_t n, uint8_t x) {
    size_t first = NONE, last = NONE;
    for (size_t i = 0; i < n; ++i)
        if (p[i] == x) {
            if (first == NONE) first = i;
            last = i;
        }
    for (int v = 0; v < NFIND; ++v)
        if (finds[v](p, n, x) != (is_rev[v] ? last : first))
            printf("FAIL %s len %zu align %zu\n", find_names[v], n, (size_t)p & 63), exit(1);
    ++cases;
}

static uint32_t want[RING];

static void expect_all(const uint8_t *p, size_t n, uint8_t x) {
    size_t cnt = 0;
    for (size_t i = 0; i < n; ++i)
        if (p[i] == x) want[cnt++] = i;
    for (int v = 0; v < NALL; ++v) {
        int bad = alls[v](p, n, x) != cnt;
        for (size_t i = 0; !bad && i < cnt; ++i) bad = ring[i] != want[v ? cnt - 1 - i : i];
        if (bad) printf("FAIL %s len %zu align %zu\n", all_names[v], n, (size_t)p & 63), exit(1);
    }
    ++cases;
}

static void set_make(set_t *s, const uint8_t *list, int count) {
    memset(s, 0, sizeof *s);
    s->count = count;
    for (int i = 0; i < count; ++i) {
        s->list[i] = list[i];
        s->bitmap[list[i] >> 3] |= 1 << (list[i] & 7);
    }
}

static void expect_set(const uint8_t *p, size_t n, const set_t *s) {
    nib_t nf = nib_make(s->bitmap);
    bm_t bf = bm_make(s->bitmap);
    size_t cnt = 0;
    for (size_t i = 0; i < n; ++i)
        if (s->bitmap[p[i] >> 3] >> (p[i] & 7) & 1) want[cnt++] = i;
    for (int v = 0; v < NSET; ++v)
        if (sets_fns[v](p, n, s, &nf, &bf) != cnt || memcmp(ring, want, cnt * sizeof *want))
            printf("FAIL %s len %zu align %zu\n", set_names[v], n, (size_t)p & 63), exit(1);
    ++cases;
}

static void verify(void) {
    size_t usable;
    uint8_t *b = guarded(1 << 14, &usable), *end = b + usable;
    static const uint8_t needles[] = {0x00, 0x7F, 0x80, 0xFF};
    static const int every[] = {0, 1, 3, 70, 700}; /* hit period; 0 = none */
    for (size_t t = 0; t < COUNT(needles); ++t)
        for (size_t e = 0; e < COUNT(every); ++e) {
            uint8_t x = needles[t];
            for (size_t i = 0; i < usable; ++i) {
                do b[i] = rnd(); while (b[i] == x);
                if (every[e] && rnd() % every[e] == 0) b[i] = x;
            }
            for (size_t n = 0; n <= 600; ++n)
                for (size_t a = 0; a < 64; ++a) {
                    expect_find(b + a, n, x), expect_find(end - n - a, n, x);
                    expect_all(b + a, n, x), expect_all(end - n - a, n, x);
                }
            for (size_t n = 4000; n <= 4200; ++n) expect_find(b + n % 64, n, x), expect_find(end - n, n, x);
        }
    /* Every match position, alone and in pairs. */
    memset(b, 1, usable);
    for (size_t n = 1; n <= 600; ++n)
        for (size_t at = 0; at < n; ++at) {
            uint8_t *p = at & 1 ? end - n : b + at % 64;
            p[at] = 0xFF;
            expect_find(p, n, 0xFF);
            size_t other = rnd() % n;
            p[other] = 0xFF;
            expect_find(p, n, 0xFF);
            p[at] = p[other] = 1;
        }
    for (int round = 0; round < 48; ++round) {
        uint8_t list[8];
        int count = 1 + rnd() % 8;
        for (int i = 0; i < count; ++i) list[i] = round < 4 ? needles[(round + i) % 4] : rnd();
        set_t s;
        set_make(&s, list, count);
        for (size_t i = 0; i < usable; ++i) b[i] = rnd() % (round % 3 ? 40 : 2) ? rnd() : list[rnd() % count];
        for (size_t n = 0; n <= 260; ++n)
            for (size_t a = 0; a < 64; a += round < 8 ? 1 : 7) expect_set(b + a, n, &s), expect_set(end - n - a, n, &s);
        for (size_t n = 4000; n <= 4070; ++n) expect_set(end - n, n, &s);
    }
    printf("PASS: all variants match scalar reference on %llu guarded cases\n", cases);
}

/* ---- timing ---- */

#define REPS 5

/* len bytes per buffer; hit 'e'/'m'/'l' = near the start, middle, far end in scan order, 'a' = absent.
 * Forward buffers and their mirrored reverse buffers are separate copies of `set` bytes. */
static void run_find(uint8_t *fdata, uint8_t *rdata, size_t set, size_t len, int mixed, size_t align, char hit) {
    size_t stride = ((mixed ? 256 : len) + 127) / 64 * 64;
    if (stride > set || (!len && !mixed && hit != 'a')) return;
    size_t cnt = set / stride, per = (1 << 22) / stride + 64;
    if (per > 1 << 16) per = 1 << 16;
    uint32_t *order = malloc((cnt + per) * sizeof *order), *lens = malloc(cnt * sizeof *lens),
             *pos = malloc(cnt * sizeof *pos);
    size_t m = visit_order(order, cnt, per), cursor = 0;
    for (size_t i = 0; i < cnt; ++i) {
        size_t n = mixed ? rnd() % 257 : len;
        lens[i] = n;
        pos[i] = !n || hit == 'a' ? UINT32_MAX : hit == 'e' ? rnd() % (n < 16 ? n : 16)
                 : hit == 'm' ? n / 2 : n - 1 - rnd() % (n < 16 ? n : 16);
        if (pos[i] != UINT32_MAX) {
            fdata[i * stride + align + pos[i]] = 0;
            rdata[i * stride + align + n - 1 - pos[i]] = 0;
        }
    }
    double best[NFIND];
    for (int v = 0; v < NFIND; ++v) best[v] = 1e18;
    for (int r = 0; r < REPS; ++r)
        for (int v = 0; v < NFIND - 1; ++v) { /* rev4pf is only timed on full scans */
            const uint8_t *data = is_rev[v] ? rdata : fdata;
            size_t s = 0;
            double t0 = now_ns();
            for (size_t i = 0; i < per; ++i) {
                uint32_t j = order[(cursor + i) % m];
                s += finds[v](data + j * stride + align, lens[j], 0);
            }
            double ns = (now_ns() - t0) / per;
            __asm__ volatile("" : : "r"(s));
            if (ns < best[v]) best[v] = ns;
            cursor += per;
        }
    for (size_t i = 0; i < cnt; ++i)
        if (pos[i] != UINT32_MAX)
            fdata[i * stride + align + pos[i]] = rdata[i * stride + align + lens[i] - 1 - pos[i]] = 1;
    char l[24] = "mixed";
    if (!mixed) snprintf(l, sizeof l, "%zu", len);
    printf("find %7s %2zu %c %7zu", l, align, hit, set >> 10);
    for (int v = 0; v < NFIND - 1; ++v) printf(" %9.2f", best[v]);
    putchar('\n');
    fflush(stdout);
    free(order), free(lens), free(pos);
}

/* Whole-buffer scan with no hit: GB/s. `endoff` misaligns the end (and the start, by the same). */
static void peak(const uint8_t *data, size_t len, size_t off) {
    size_t calls = (64u << 20) / len;
    if (!calls) calls = 1;
    double best[NFIND] = {0};
    for (int r = 0; r < REPS; ++r)
        for (int v = 0; v < NFIND; ++v) {
            size_t s = 0;
            double t0 = now_ns();
            for (size_t i = 0; i < calls; ++i) {
                const uint8_t *p = data + off;
                __asm__ volatile("" : "+r"(p));
                s += finds[v](p, len, 0);
            }
            double rate = (double)calls * len / (now_ns() - t0);
            __asm__ volatile("" : : "r"(s));
            if (rate > best[v]) best[v] = rate;
        }
    printf("peak %7zu %2zu", len >> 10, off);
    for (int v = 0; v < NFIND; ++v) printf(" %9.1f", best[v]);
    putchar('\n');
    fflush(stdout);
}

/* Random hits with mean period `every`; ns per 64 bytes, over consecutive 16 KB chunks. */
static void run_all_hits(uint8_t *data, size_t set, int every) {
    for (size_t i = 0; i < set; ++i) data[i] = rnd() % every ? 1 : 0;
    size_t chunk = 16 << 10, cnt = set / chunk, per = 64, cursor = 0;
    double best[NALL];
    for (int v = 0; v < NALL; ++v) best[v] = 1e18;
    for (int r = 0; r < REPS; ++r)
        for (int v = 0; v < NALL; ++v) {
            size_t s = 0;
            double t0 = now_ns();
            for (size_t i = 0; i < per; ++i) s += alls[v](data + (cursor + i) % cnt * chunk, chunk, 0);
            double ns = (now_ns() - t0) / (per * chunk / 64);
            __asm__ volatile("" : : "r"(s));
            if (ns < best[v]) best[v] = ns;
            cursor += per;
        }
    printf("all %3d %7zu", every, set >> 10);
    for (int v = 0; v < NALL; ++v) printf(" %11.2f", best[v]);
    putchar('\n');
    memset(data, 1, set);
}

/* Byte-set find-all. `piece` = length of each independently processed string (0 = 16 KB chunk);
 * every = mean hit period (0 = none). Prints ns per call site: per hit, or per string if no hits. */
static void run_set(uint8_t *data, size_t set, int every, size_t piece, size_t align) {
    static const uint8_t html[] = {'"', '&', '\'', '<', '>'};
    set_t s;
    set_make(&s, html, 5);
    nib_t nf = nib_make(s.bitmap);
    bm_t bf = bm_make(s.bitmap);
    for (size_t i = 0; i < set + 64; ++i) data[i] = every && rnd() % every == 0 ? html[rnd() % 5] : 'a' + rnd() % 26;
    size_t len = piece ? piece : 16 << 10, stride = piece ? (len + 127) / 64 * 64 : len;
    size_t cnt = set / stride, per = (1 << 20) / stride + 1, cursor = 0;
    uint32_t *order = malloc((cnt + per) * sizeof *order);
    size_t m = visit_order(order, cnt, per);
    double best[NSET];
    for (int v = 0; v < NSET; ++v) best[v] = 1e18;
    for (int r = 0; r < REPS; ++r)
        for (int v = 0; v < NSET; ++v) {
            size_t hits = 0;
            double t0 = now_ns();
            for (size_t i = 0; i < per; ++i)
                hits += sets_fns[v](data + order[(cursor + i) % m] * stride + align, len, &s, &nf, &bf);
            double ns = (now_ns() - t0) / (every ? hits + (hits == 0) : per);
            __asm__ volatile("" : : "r"(hits));
            if (ns < best[v]) best[v] = ns;
            cursor += per; /* each variant sees fresh strings, so hit counts differ only by sampling */
        }
    printf("set %3d %5zu %2zu %7zu", every, piece, align, set >> 10);
    for (int v = 0; v < NSET; ++v) printf(" %12.2f", best[v]);
    putchar('\n');
    fflush(stdout);
    free(order);
}

int main(void) {
    verify();
    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1];
    uint8_t *f = guarded(max + 128, NULL), *r = guarded(max + 128, NULL);
    memset(f, 1, max + 128), memset(r, 1, max + 128);
    static const size_t aligns[] = {0, 1};

    printf("peak      KB of");
    for (int v = 0; v < NFIND; ++v) printf(" %9s", find_names[v]);
    puts("  (GB/s)");
    for (size_t s = 0; s < COUNT(BENCH_SETS); ++s)
        for (size_t a = 0; a < COUNT(aligns); ++a) peak(f, BENCH_SETS[s], aligns[a]);

    printf("find     len al h  set_KB");
    for (int v = 0; v < NFIND - 1; ++v) printf(" %9s", find_names[v]);
    puts("  (ns/call)");
    for (size_t li = 0; li <= COUNT(BENCH_LENS); ++li)
        for (size_t a = 0; a < COUNT(aligns); ++a)
            for (const char *h = "emla"; *h; ++h)
                for (size_t si = 0; si < COUNT(BENCH_SETS); ++si) {
                    int mixed = li == COUNT(BENCH_LENS);
                    run_find(f, r, BENCH_SETS[si], mixed ? 0 : BENCH_LENS[li], mixed, aligns[a], *h);
                }

    printf("all every  set_KB");
    for (int v = 0; v < NALL; ++v) printf(" %11s", all_names[v]);
    puts("  (ns per 64 B)");
    static const int every[] = {1, 5, 16, 64, 256};
    for (size_t s = 0; s < COUNT(BENCH_SETS); ++s)
        for (size_t e = 0; e < COUNT(every); ++e) run_all_hits(f, BENCH_SETS[s], every[e]);

    printf("set every piece al  set_KB");
    for (int v = 0; v < NSET; ++v) printf(" %12s", set_names[v]);
    puts("  (ns per hit; every=0: ns per string)");
    static const size_t pieces[] = {1, 8, 16, 64, 65, 256};
    for (size_t s = 0; s < COUNT(BENCH_SETS); ++s)
        for (size_t a = 0; a < COUNT(aligns); ++a) {
            for (size_t e = 0; e < COUNT(every); ++e) run_set(f, BENCH_SETS[s], every[e], 0, aligns[a]);
            run_set(f, BENCH_SETS[s], 0, 0, aligns[a]);
            for (size_t p = 0; p < COUNT(pieces); ++p) run_set(f, BENCH_SETS[s], 0, pieces[p], aligns[a]);
        }
    return 0;
}
