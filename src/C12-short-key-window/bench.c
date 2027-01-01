/* C12: loading 4 short keys from a contiguous tape into the 4 lanes of a ZMM.
 * xmm: 4 masked XMM loads + inserts. w64 / w128: one / two ZMM loads at the first key + vpermb /
 * vpermi2b, falling back to xmm when the 4 prefixes do not fit. Each lane gets the first 16 bytes
 * of its key, zero-padded.
 * Variants keeping loads in bounds: masked (xmm, w64, w128, w64nb), unmasked with a padded copy of
 * the tape end (xmmu, w64c, w64cnb), or a window slid back from the end (w64s).
 * *nb: no fit check, only valid when every key is <= 16 B. */
#include <immintrin.h>
#include "bench.h"

#define AI static inline __attribute__((always_inline))

enum { XMM, XMMU, W64, W64C, W64S, W128, W64NB, W64CNB, NV };
static const char *names[NV] = {"xmm", "xmmu", "w64", "w64c", "w64s", "w128", "w64nb", "w64cnb"};
static const int width[NV] = {0, 0, 64, 64, 64, 128, 64, 64};
#define NO_CHECK(v) ((v) == W64NB || (v) == W64CNB)

static uint8_t spread_idx[64], iota_idx[64];

typedef struct {
    const uint8_t *data; /* first byte of the tape */
    const uint32_t *off; /* n + 1 offsets */
    size_t end;          /* off[n]: nothing at or past data + end may be read */
    size_t copied_from;  /* w64c: windows from here on read the padded copy */
    uint8_t copy[128] __attribute__((aligned(64)));
} tape_t;

static void tape_init(tape_t *t, const uint8_t *data, const uint32_t *off, size_t n) {
    t->data = data, t->off = off, t->end = off[n];
    t->copied_from = t->end < 64 ? 0 : t->end - 64;
    memset(t->copy, 0, sizeof t->copy);
    memcpy(t->copy, data + t->copied_from, t->end - t->copied_from);
}

AI __mmask64 upto64(size_t n) { return _bzhi_u64(~0ULL, n > 64 ? 64 : n); }

AI __m512i load_xmm(const tape_t *t, const uint32_t *off, unsigned keys) {
    __m128i x[4];
#pragma GCC unroll 4
    for (unsigned k = 0; k < 4; ++k) {
        uint32_t start = k < keys ? off[k] : 0, len = k < keys ? off[k + 1] - off[k] : 0;
        x[k] = _mm_maskz_loadu_epi8(_bzhi_u32(0xFFFF, len > 16 ? 16 : len), t->data + start);
    }
    __m512i v = _mm512_castsi128_si512(x[0]);
    v = _mm512_inserti32x4(v, x[1], 1);
    v = _mm512_inserti32x4(v, x[2], 2);
    return _mm512_inserti32x4(v, x[3], 3);
}

/* Unmasked 16 B loads, zeroed afterwards; keys in the last 64 B of the tape come from the copy. */
AI __m512i load_xmmu(const tape_t *t, const uint32_t *off) {
    __m128i x[4];
#pragma GCC unroll 4
    for (unsigned k = 0; k < 4; ++k) {
        size_t start = off[k];
        uint32_t len = off[k + 1] - off[k];
        const uint8_t *p = start < t->copied_from ? t->data + start : t->copy + (start - t->copied_from);
        x[k] = _mm_maskz_mov_epi8(_bzhi_u32(0xFFFF, len > 16 ? 16 : len), _mm_loadu_si128((const void *)p));
    }
    __m512i v = _mm512_castsi128_si512(x[0]);
    v = _mm512_inserti32x4(v, x[1], 1);
    v = _mm512_inserti32x4(v, x[2], 2);
    return _mm512_inserti32x4(v, x[3], 3);
}

/* Byte indices (start[lane] + 0..15) and the mask of bytes inside each key. */
AI __m512i window_index(const uint32_t *off, __m512i spread, __m512i iota, __mmask64 *live) {
    __m128i lo = _mm_loadu_si128((const void *)off), hi = _mm_loadu_si128((const void *)(off + 1));
    __m128i starts = _mm_sub_epi32(lo, _mm_set1_epi32(off[0]));
    __m128i lens = _mm_min_epu32(_mm_sub_epi32(hi, lo), _mm_set1_epi32(16));
    __m512i s = _mm512_permutexvar_epi8(spread, _mm512_castsi128_si512(starts));
    __m512i l = _mm512_permutexvar_epi8(spread, _mm512_castsi128_si512(lens));
    *live = _mm512_cmplt_epu8_mask(iota, l);
    return _mm512_add_epi8(iota, s);
}

AI int fits(const uint32_t *off, unsigned w) {
    uint32_t last = off[4] - off[3];
    return (size_t)(off[3] - off[0]) + (last > 16 ? 16 : last) <= w;
}

/* `spread` and `iota` come from the caller so they stay in registers: loaded inside, gcc 14
 * reloads them on every iteration because of the fallback path. */
AI __m512i load4(const tape_t *t, const uint32_t *off, __m512i spread, __m512i iota, const int v) {
    if (v == XMMU) return load_xmmu(t, off);
    if (v == XMM || (!NO_CHECK(v) && __builtin_expect(!fits(off, width[v]), 0))) return load_xmm(t, off, 4);
    __mmask64 live;
    __m512i idx = window_index(off, spread, iota, &live);
    size_t at = off[0], left = t->end - at;
    if (v == W128) {
        __m512i a = _mm512_maskz_loadu_epi8(upto64(left), t->data + at);
        __m512i b = _mm512_maskz_loadu_epi8(upto64(left > 64 ? left - 64 : 0), t->data + at + 64);
        return _mm512_maskz_permutex2var_epi8(live, a, idx, b);
    }
    __m512i window;
    if (v == W64C || v == W64CNB)
        window = _mm512_loadu_si512(at < t->copied_from ? t->data + at : t->copy + (at - t->copied_from));
    else if (v == W64S) {
        /* Slide the window back so that it ends at the tape end. Tapes under 64 B stay masked. */
        size_t from = at < t->copied_from ? at : t->copied_from;
        window = _mm512_maskz_loadu_epi8(upto64(t->end - from), t->data + from);
        idx = _mm512_add_epi8(idx, _mm512_set1_epi8(at - from));
    } else
        window = _mm512_maskz_loadu_epi8(upto64(left), t->data + at);
    return _mm512_maskz_permutexvar_epi8(live, idx, window);
}

#define K0 0x243F6A8885A308D3ULL
#define K1 0x13198A2E03707344ULL

/* A few AES rounds per lane, as a stand-in for the consumer of the 4 blocks. */
AI __m256i mix4(__m512i block, const uint32_t *off, unsigned keys) {
    __m512i k = _mm512_broadcast_i32x4(_mm_set_epi64x(K1, K0));
    __m128i lens = _mm_sub_epi32(_mm_loadu_si128((const void *)(off + 1)), _mm_loadu_si128((const void *)off));
    if (keys < 4) lens = _mm_maskz_mov_epi32(_bzhi_u32(0xF, keys), lens);
    __m512i len = _mm512_maskz_permutexvar_epi32(
        0x1111, _mm512_setr_epi32(0, 0, 0, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0), _mm512_castsi128_si512(lens));
    __m512i x = _mm512_aesenc_epi128(_mm512_xor_si512(block, k), k);
    x = _mm512_aesenc_epi128(x, _mm512_add_epi64(k, len));
    x = _mm512_aesenc_epi128(x, block);
    return _mm512_castsi512_si256(_mm512_permutexvar_epi64(_mm512_setr_epi64(0, 2, 4, 6, 0, 0, 0, 0), x));
}

/* Fewer than 4 keys left: offsets past the tape are not readable. */
static __attribute__((noinline)) void rest(const tape_t *t, size_t row, unsigned keys, uint64_t *out) {
    uint32_t off[5] = {0};
    for (unsigned k = 0; k <= 4; ++k) off[k] = t->off[row + (k < keys ? k : keys)];
    _mm256_mask_storeu_epi64(out, _bzhi_u32(0xF, keys), mix4(load_xmm(t, off, keys), off, keys));
}

#define KERNEL(name, v)                                                                              \
    static __attribute__((noinline)) void hash_##name(const tape_t *t, size_t n, uint64_t *out) {    \
        __m512i spread = _mm512_loadu_si512(spread_idx), iota = _mm512_loadu_si512(iota_idx);        \
        size_t row = 0;                                                                              \
        for (; row + 4 <= n; row += 4)                                                               \
            _mm256_storeu_si256((void *)(out + row),                                                 \
                                mix4(load4(t, t->off + row, spread, iota, v), t->off + row, 4));     \
        if (row < n) rest(t, row, n - row, out + row);                                               \
    }                                                                                                \
    /* Batches in the order given; output wraps so that it stays in L1. */                           \
    static __attribute__((noinline)) void batches_##name(const tape_t *t, const uint32_t *order,     \
                                                         size_t m, uint64_t *out) {                  \
        __m512i spread = _mm512_loadu_si512(spread_idx), iota = _mm512_loadu_si512(iota_idx);        \
        for (size_t i = 0; i < m; ++i) {                                                             \
            const uint32_t *off = t->off + 4 * (size_t)order[i];                                     \
            _mm256_storeu_si256((void *)(out + 4 * (i & 511)),                                       \
                                mix4(load4(t, off, spread, iota, v), off, 4));                       \
        }                                                                                            \
    }
KERNEL(xmm, XMM)
KERNEL(xmmu, XMMU)
KERNEL(w64cnb, W64CNB)
KERNEL(w64, W64)
KERNEL(w64c, W64C)
KERNEL(w64s, W64S)
KERNEL(w128, W128)
KERNEL(w64nb, W64NB)
static void (*const hashers[NV])(const tape_t *, size_t, uint64_t *) = {
    hash_xmm, hash_xmmu, hash_w64, hash_w64c, hash_w64s, hash_w128, hash_w64nb, hash_w64cnb};
static void (*const runners[NV])(const tape_t *, const uint32_t *, size_t, uint64_t *) = {
    batches_xmm, batches_xmmu, batches_w64, batches_w64c, batches_w64s, batches_w128, batches_w64nb, batches_w64cnb};

static uint64_t reference(const uint8_t *key, uint32_t len) {
    uint8_t buf[16] = {0};
    for (uint32_t i = 0; i < len && i < 16; ++i) buf[i] = key[i];
    __m128i block = _mm_loadu_si128((const void *)buf), k = _mm_set_epi64x(K1, K0);
    __m128i x = _mm_aesenc_si128(_mm_xor_si128(block, k), k);
    x = _mm_aesenc_si128(x, _mm_add_epi64(k, _mm_set_epi64x(0, len)));
    x = _mm_aesenc_si128(x, block);
    return _mm_cvtsi128_si64(x);
}

/* A key-length distribution: `fixed` >= 0, else uniform lo..hi with a `1/rare` share of 40..64 B keys. */
typedef struct {
    const char *name;
    long fixed;
    unsigned lo, hi, rare;
} dist_t;

static uint32_t draw(const dist_t *d) {
    if (d->fixed >= 0) return d->fixed;
    if (d->rare && rnd() % d->rare == 0) return 40 + rnd() % 25;
    return d->lo + rnd() % (d->hi - d->lo + 1);
}

static unsigned long long cases;

static void expect(const uint8_t *data, const uint32_t *off, size_t n, unsigned max_len) {
    static uint64_t out[1024], ref[1024];
    tape_t t;
    tape_init(&t, data, off, n);
    for (size_t i = 0; i < n; ++i) ref[i] = reference(data + off[i], off[i + 1] - off[i]);
    for (int v = 0; v < NV; ++v) {
        if (NO_CHECK(v) && max_len > 16) continue;
        memset(out, 0xA5, (n + 4) * 8);
        hashers[v](&t, n, out);
        int bad = memcmp(out, ref, n * 8);
        for (size_t i = n; i < n + 4; ++i) bad |= out[i] != 0xA5A5A5A5A5A5A5A5ULL;
        if (bad) printf("FAIL %s n %zu max_len %u align %zu\n", names[v], n, max_len, (size_t)data & 63), exit(1);
    }
    /* Shuffled-batch entry points on whole batches. */
    static uint32_t order[256];
    size_t m = n / 4;
    for (size_t i = 0; i < m; ++i) order[i] = m - 1 - i;
    for (int v = 0; v < NV; ++v) {
        if (NO_CHECK(v) && max_len > 16) continue;
        runners[v](&t, order, m, out);
        for (size_t i = 0; i < m; ++i)
            if (memcmp(out + 4 * i, ref + 4 * order[i], 32)) printf("FAIL batches %s n %zu\n", names[v], n), exit(1);
    }
    ++cases;
}

/* Offsets array that ends at a guard page, so reading past off[n] faults. */
static uint32_t *off_end;

static void check_tape(uint8_t *start, uint8_t *end, const dist_t *d, size_t n, unsigned max_len) {
    uint32_t *off = off_end - (n + 1);
    off[0] = 0;
    for (size_t i = 0; i < n; ++i) off[i + 1] = off[i] + draw(d);
    for (size_t a = 0; a < 64; ++a) {
        expect(start + a, off, n, max_len);
        expect(end - off[n] - a, off, n, max_len);
    }
}

static void verify(void) {
    size_t usable, off_usable;
    uint8_t *b = guarded(1 << 20, &usable);
    off_end = (uint32_t *)(guarded(1 << 14, &off_usable) + off_usable);
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, -1};
    static const dist_t mixed[] = {{"", -1, 0, 16, 0}, {"", -1, 0, 32, 0},  {"", -1, 1, 16, 4},
                                   {"", -1, 0, 64, 0}, {"", -1, 0, 140, 0}, {"", -1, 40, 64, 0}};
    for (size_t x = 0; x < COUNT(fills); ++x) {
        for (size_t i = 0; i < usable; ++i) b[i] = fills[x] < 0 ? (int)(rnd() & 255) : fills[x];
        /* Every fixed length 0..140, then mixtures; every key count 0..40 and some longer tapes. */
        for (unsigned len = 0; len <= 140; ++len) {
            dist_t d = {"", len, 0, 0, 0};
            for (size_t n = 0; n <= 9; ++n) check_tape(b, b + usable, &d, n, len);
        }
        for (size_t c = 0; c < COUNT(mixed); ++c) {
            unsigned max_len = mixed[c].rare ? 64 : mixed[c].hi;
            for (size_t n = 0; n <= 40; ++n) check_tape(b, b + usable, &mixed[c], n, max_len);
            for (size_t n = 127; n <= 131; ++n) check_tape(b, b + usable, &mixed[c], n, max_len);
        }
    }
    printf("PASS: all loaders match the scalar reference on %llu guarded tapes\n", cases);
}

static int miss_fd;
static uint64_t sink[2048];

/* ns and branch misses per batch of 4 keys over a tape of about `set` key bytes. */
static void run(const dist_t *d, size_t set, int shuffled, uint8_t *data, uint32_t *off) {
    size_t n = 0, bytes = 0, cap = 32u << 20;
    unsigned max_len = 0;
    rng = 88172645463325252ULL + set;
    while (n < cap) {
        uint32_t len = draw(d);
        if (bytes + len > set || (d->fixed == 0 && n == 4096)) break;
        off[n] = bytes, bytes += len, ++n;
        if (len > max_len) max_len = len;
    }
    n &= ~(size_t)3;
    if (!n) return;
    off[n] = n == 0 ? 0 : off[n - 1] + (d->fixed >= 0 ? (uint32_t)d->fixed : draw(d));
    size_t batches = n / 4, min = 1 << 20;
    size_t passes = (min + batches - 1) / batches, m = batches * passes;
    uint32_t *order = malloc(m * sizeof *order);
    if (shuffled)
        visit_order(order, batches, min);
    else
        for (size_t i = 0; i < m; ++i) order[i] = i % batches;
    tape_t t;
    tape_init(&t, data, off, n);
    size_t miss64 = 0, miss128 = 0;
    for (size_t i = 0; i < batches; ++i) miss64 += !fits(off + 4 * i, 64), miss128 += !fits(off + 4 * i, 128);

    double best[NV];
    uint64_t misses[NV];
    for (int v = 0; v < NV; ++v) best[v] = 1e18, misses[v] = ~0ULL;
    for (int r = 0; r < 5; ++r)
        for (int v = 0; v < NV; ++v) {
            if (NO_CHECK(v) && max_len > 16) continue;
            uint64_t c = counter_read(miss_fd);
            double t0 = now_ns();
            runners[v](&t, order, m, sink);
            double ns = (now_ns() - t0) / m;
            c = counter_read(miss_fd) - c;
            if (ns < best[v]) best[v] = ns;
            if (c / (m / 1000) < misses[v]) misses[v] = c / (m / 1000);
        }
    printf("load %-8s %8zu %-4s %6.1f %6.1f", d->name, set >> 10, shuffled ? "shuf" : "seq",
           100.0 * miss64 / batches, 100.0 * miss128 / batches);
    for (int v = 0; v < NV; ++v)
        if (NO_CHECK(v) && max_len > 16) printf("       -");
        else printf(" %7.3f", best[v]);
    for (int v = 0; v < NV; ++v)
        if ((NO_CHECK(v) && max_len > 16) || miss_fd < 0) printf("       -");
        else printf(" %7.3f", misses[v] / 1000.0);
    putchar('\n');
    fflush(stdout);
    free(order);
}

/* Whole-tape calls on 8 keys, ns/call: the tape ends at a guard page or 2 KB before it. */
static void tail(const dist_t *d, uint8_t *page_end) {
    static uint32_t off[9];
    static uint64_t out[16];
    rng = 12345;
    off[0] = 0;
    for (int i = 0; i < 8; ++i) off[i + 1] = off[i] + draw(d);
    for (int guard = 1; guard >= 0; --guard) {
        tape_t t;
        tape_init(&t, page_end - off[8] - (guard ? 0 : 2048), off, 8);
        double best[NV];
        for (int v = 0; v < NV; ++v) best[v] = 1e18;
        for (int r = 0; r < 5; ++r)
            for (int v = 0; v < NV; ++v) {
                double t0 = now_ns();
                for (int i = 0; i < 20000; ++i) {
                    __asm__ volatile("" : : "r"(&t) : "memory");
                    hashers[v](&t, 8, out);
                }
                double ns = (now_ns() - t0) / 20000;
                if (ns < best[v]) best[v] = ns;
            }
        printf("tail %-8s %-5s", d->name, guard ? "guard" : "mid");
        for (int v = 0; v < NV; ++v) printf(" %8.2f", best[v]);
        putchar('\n');
    }
}

int main(void) {
    for (int i = 0; i < 64; ++i) spread_idx[i] = i / 16 * 4, iota_idx[i] = i % 16;
    verify();
    miss_fd = branch_miss_open();

    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1], usable;
    uint8_t *data = guarded(max + 4096, &usable);
    for (size_t i = 0; i < usable; ++i) data[i] = rnd();
    uint32_t *off = malloc(((32u << 20) + 1) * sizeof *off);
    memset(off, 0, ((32u << 20) + 1) * sizeof *off);

    static const dist_t dists[] = {
        {"fix8", 8, 0, 0, 0},     {"fix16", 16, 0, 0, 0},    {"u1-16", -1, 1, 16, 0}, {"rare64", -1, 1, 16, 64},
        {"rare16", -1, 1, 16, 16}, {"rare4", -1, 1, 16, 4}, {"u1-32", -1, 1, 32, 0}, {"u1-64", -1, 1, 64, 0},
        {"u40-64", -1, 40, 64, 0}};
    puts("kind dist       set_KB order  %>64  %>128  (ns per 4 keys: xmm xmmu w64 w64c w64s w128 w64nb w64cnb)  (branch misses per 4 keys: same)");
    for (size_t c = 0; c < COUNT(dists); ++c)
        for (size_t s = 0; s < COUNT(BENCH_SETS); ++s)
            for (int shuffled = 0; shuffled < 2; ++shuffled) run(&dists[c], BENCH_SETS[s], shuffled, data, off);
    /* Fixed key lengths around the vector and page sizes; at least 256 keys. */
    for (size_t li = 0; li < COUNT(BENCH_LENS); ++li) {
        size_t len = BENCH_LENS[li], set = 256 * len;
        char name[24];
        snprintf(name, sizeof name, "L%zu", len);
        dist_t d = {name, len, 0, 0, 0};
        if (set < 16 << 10) set = 16 << 10;
        if (set > max) set = max;
        run(&d, set, 1, data, off);
    }
    puts("kind dist     where       xmm     xmmu      w64     w64c     w64s     w128    w64nb   w64cnb  (ns per 8-key call)");
    tail(&dists[0], data + usable);
    tail(&dists[2], data + usable);
    return 0;
}
