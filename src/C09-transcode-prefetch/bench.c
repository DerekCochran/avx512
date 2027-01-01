/* C09: software prefetch in a sequential load-transform-store loop whose advance depends on the data. */
#include <immintrin.h>
#include "bench.h"

#define NI static __attribute__((noinline))
#define AI static inline __attribute__((always_inline))
#define SCALAR_ONLY __attribute__((noinline, optimize("no-tree-vectorize")))

#define MARK 0xFE /* a window ends just after the first MARK */
#define LEAD 0xC3 /* its continuation byte also folds, so a window must not end on it */
#define SKEW 2112 /* destination offset modulo 4096 that avoids congruence with the source */

/* Reference: lower-case ASCII, plus the Latin-1 capitals C3 80..9E. */
SCALAR_ONLY static void reference(const uint8_t *s, uint8_t *d, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        uint8_t c = s[i];
        int up = (uint8_t)(c - 'A') < 26 || (i && s[i - 1] == LEAD && (uint8_t)(c - 0x80) < 31);
        d[i] = up ? c + 0x20 : c;
    }
}

/* rd/rw: distance in bytes of one read (T0) or write (ET0) prefetch per iteration, 0 = none.
 * sz: the four read prefetches of StringZilla's uncased fold.
 * fixed: control with a constant 64 B advance; a lead in the last lane is carried in a mask instead.
 * store = 0: control without the destination stream.
 * plain: full windows use an unmasked load; otherwise every load is `vmovdqu8{z}` with a runtime mask. */
AI void fold(const uint8_t *s, uint8_t *d, size_t n, const int rd, const int rw, const int sz,
             const int fixed, const int store, const int plain) {
    size_t pos = 0;
    uint64_t carry = 0;
    __m512i sink = _mm512_setzero_si512();
    while (pos < n) {
        if (sz) {
            _mm_prefetch((const char *)s + pos + 1024, _MM_HINT_T1);
            _mm_prefetch((const char *)s + pos + 512, _MM_HINT_T0);
            _mm_prefetch((const char *)s + pos + 576, _MM_HINT_T0);
            _mm_prefetch((const char *)s + pos + 640, _MM_HINT_T0);
        }
        if (rd) _mm_prefetch((const char *)s + pos + rd, _MM_HINT_T0);
        if (rw) _mm_prefetch((const char *)d + pos + rw, _MM_HINT_ET0);
        size_t rem = n - pos;
        uint64_t valid = _bzhi_u64(~0ULL, rem < 64 ? rem : 64);
        __m512i v = plain && rem >= 64 ? _mm512_loadu_si512(s + pos) : _mm512_maskz_loadu_epi8(valid, s + pos);
        uint64_t upper = _mm512_cmplt_epu8_mask(_mm512_sub_epi8(v, _mm512_set1_epi8('A')), _mm512_set1_epi8(26));
        uint64_t lead = _mm512_cmpeq_epi8_mask(v, _mm512_set1_epi8((char)LEAD));
        uint64_t latin = (lead << 1 | carry) &
                         _mm512_cmplt_epu8_mask(_mm512_sub_epi8(v, _mm512_set1_epi8((char)0x80)), _mm512_set1_epi8(31));
        __m512i r = _mm512_mask_add_epi8(v, upper | latin, v, _mm512_set1_epi8(0x20));
        size_t step;
        if (fixed) {
            step = rem < 64 ? rem : 64;
            carry = lead >> 63;
        } else {
            uint64_t stop = _mm512_cmpeq_epi8_mask(v, _mm512_set1_epi8((char)MARK));
            step = _tzcnt_u64(stop) + 1; /* 65 if no mark */
            size_t cap = rem < 64 ? rem : 64;
            step = step < cap ? step : cap;
            step -= step < rem && ((lead >> (step - 1)) & 1);
        }
        if (store) _mm512_mask_storeu_epi8(d + pos, _bzhi_u64(~0ULL, step), r);
        else sink = _mm512_xor_si512(sink, r);
        pos += step;
    }
    if (!store) __asm__ volatile("" : : "v"(sink));
}

#define VARIANTS(X)                                                                                \
    X(none, 0, 0, 0) X(none2, 0, 0, 0) X(sz4, 0, 0, 1) X(r256, 256, 0, 0) X(r512, 512, 0, 0)       \
    X(r1024, 1024, 0, 0) X(r2048, 2048, 0, 0) X(r4096, 4096, 0, 0) X(w512, 0, 512, 0)              \
    X(w1024, 0, 1024, 0) X(w4096, 0, 4096, 0) X(rw1024, 1024, 1024, 0)
#define DEFINE(name, rd, rw, sz)                                                                   \
    NI void name(const uint8_t *s, uint8_t *d, size_t n) { fold(s, d, n, rd, rw, sz, 0, 1, 0); }    \
    NI void fixed_##name(const uint8_t *s, uint8_t *d, size_t n) { fold(s, d, n, rd, rw, sz, 1, 1, 0); } \
    NI void plain_##name(const uint8_t *s, uint8_t *d, size_t n) { fold(s, d, n, rd, rw, sz, 0, 1, 1); } \
    NI void pfixed_##name(const uint8_t *s, uint8_t *d, size_t n) { fold(s, d, n, rd, rw, sz, 1, 1, 1); }
VARIANTS(DEFINE)
#define LOAD_ONLY(name, rd, fixed, plain)                                                          \
    NI void name(const uint8_t *s, uint8_t *d, size_t n) { fold(s, d, n, rd, 0, 0, fixed, 0, plain); }
LOAD_ONLY(load_none, 0, 0, 0) LOAD_ONLY(load_r1024, 1024, 0, 0)
LOAD_ONLY(fixed_load_none, 0, 1, 0) LOAD_ONLY(fixed_load_r1024, 1024, 1, 0)
LOAD_ONLY(plain_load_none, 0, 0, 1) LOAD_ONLY(plain_load_r1024, 1024, 0, 1)
LOAD_ONLY(pfixed_load_none, 0, 1, 1) LOAD_ONLY(pfixed_load_r1024, 1024, 1, 1)

typedef void (*fn)(const uint8_t *, uint8_t *, size_t);
#define PTR(name, rd, rw, sz) name,
#define FPTR(name, rd, rw, sz) fixed_##name,
#define PPTR(name, rd, rw, sz) plain_##name,
#define PFPTR(name, rd, rw, sz) pfixed_##name,
#define STR(name, rd, rw, sz) #name,
static const char *names[] = {VARIANTS(STR)};
#define NV COUNT(names)
/* [plain load][constant advance][prefetch variant] */
static const fn var[2][2][NV] = {{{VARIANTS(PTR)}, {VARIANTS(FPTR)}}, {{VARIANTS(PPTR)}, {VARIANTS(PFPTR)}}};
/* [plain load][constant advance][1024 B read prefetch] */
static const fn load_only[2][2][2] = {{{load_none, load_r1024}, {fixed_load_none, fixed_load_r1024}},
                                      {{plain_load_none, plain_load_r1024}, {pfixed_load_none, pfixed_load_r1024}}};
static const char *loads[] = {"masked", "plain"};
#define R1024 5
#define W1024 9 /* indices into names[] */

/* Data modes: distance between marks is uniform in [lo, hi]; lo = 0 means no marks. */
static const struct mode { const char *name; int lo, hi, fixed; } modes[] = {
    {"const", 0, 0, 1}, {"s64", 0, 0, 0}, {"u49_64", 49, 64, 0}, {"u8_23", 8, 23, 0}, {"u1_8", 1, 8, 0}};

static void fill(uint8_t *s, size_t n, const struct mode *m) {
    for (size_t i = 0; i < n; ++i) { /* ASCII letters and punctuation with some Latin-1 pairs */
        uint64_t x = rnd();
        s[i] = 32 + x % 95;
        if ((x >> 32) % 16 == 0 && i + 1 < n) s[i] = LEAD, s[++i] = 0x80 + (x >> 40) % 64;
    }
    if (!m->lo) return;
    for (size_t i = 0; i < n;) {
        i += m->lo + rnd() % (m->hi - m->lo + 1);
        if (i <= n) s[i - 1] = MARK;
    }
}

static unsigned long long cases;

static void expect(const uint8_t *s, size_t n, uint8_t *dend, uint8_t *ref) {
    uint8_t *d = dend - n;
    reference(s, ref, n);
    for (size_t v = 0; v < NV; ++v)
        for (int f = 0; f < 4; ++f) {
            memset(d, 0xA5, n);
            var[f >> 1][f & 1][v](s, d, n);
            if (memcmp(d, ref, n))
                printf("FAIL %s %s%s n %zu align %zu\n", loads[f >> 1], f & 1 ? "const_" : "", names[v], n,
                       (size_t)s & 63), exit(1);
        }
    ++cases;
}

static void verify(void) {
    size_t usable, out_usable;
    uint8_t *b = guarded(1 << 21, &usable), *end = b + usable, *dend = guarded(1 << 21, &out_usable) + out_usable;
    uint8_t *ref = malloc(1 << 21);
    /* fills: constant bytes, then LEAD/continuation pairs in both phases, marks, random mixes */
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, 'A', LEAD, MARK, -1, -2, -3, -4};
    for (size_t x = 0; x < COUNT(fills); ++x) {
        int k = fills[x];
        for (size_t i = 0; i < usable; ++i)
            b[i] = k >= 0    ? k
                   : k == -1 ? (int)(rnd() & 255)
                   : k == -2 ? (i & 1 ? 0x80 : LEAD)
                   : k == -3 ? (i & 1 ? LEAD : 0x9E)
                             : (int)((const uint8_t[]){LEAD, 0x80, 0x9E, 0x9F, 'A', 'Z', MARK, '@'})[rnd() & 7];
        for (size_t n = 0; n <= 300; ++n)
            for (size_t a = 0; a < 64; ++a) expect(b + a, n, dend, ref), expect(end - n - a, n, dend, ref);
        for (size_t l = 0; l < COUNT(BENCH_LENS); ++l)
            for (size_t n = BENCH_LENS[l] > 300 ? BENCH_LENS[l] - 2 : 301; BENCH_LENS[l] > 300 && n <= BENCH_LENS[l] + 2; ++n)
                expect(b + (n & 63), n, dend, ref), expect(end - n, n, dend, ref);
    }
    /* every position of a single mark and of a single upper-case letter or pair */
    memset(b, '.', usable);
    for (size_t at = 0; at < 300; ++at) {
        b[at] = MARK, expect(b, 300, dend, ref);
        b[at] = 'Q', expect(b, 300, dend, ref);
        b[at] = LEAD, b[at + 1] = 0x81, expect(b, 300, dend, ref);
        b[at] = b[at + 1] = '.';
    }
    printf("PASS: all variants match the scalar reference on %llu guarded inputs\n", cases);
}

/* One long call. `set` is the footprint: half source, half destination. Sets up to 512 KB repeat one
 * pass; larger ones time a segment per sample and move on, so a segment is revisited only after the
 * whole set has been streamed. */
static void stream(const struct mode *m, int plain, const uint8_t *s, uint8_t *dbase, size_t set,
                   size_t off, size_t skew) {
    uint8_t *d = dbase + skew; /* skew 0: destination and source agree modulo 4096 */
    size_t n = set / 2 - 64, seg = set <= (512 << 10) ? n : set <= (16 << 20) ? n : 8 << 20;
    size_t passes = seg >= (4 << 20) ? 1 : (4 << 20) / seg, at = 0;
    const fn *f = var[plain][m->fixed];
    double best[NV] = {0};
    for (size_t v = 0; v < NV; ++v) f[v](s + off, d + off, n);
    for (int r = 0; r < 9; ++r)
        for (size_t i = 0; i < NV; ++i) {
            size_t v = (i + r) % NV;
            if (at + seg > n) at = 0;
            double t0 = now_ns();
            for (size_t p = 0; p < passes; ++p) f[v](s + off + at, d + off + at, seg);
            double rate = (double)seg * passes / (now_ns() - t0);
            if (rate > best[v]) best[v] = rate;
            if (seg < n) at += seg;
        }
    printf("stream %-6s %-6s %7zu %5zu %zu", loads[plain], m->name, set >> 10, skew, off);
    for (size_t v = 0; v < NV; ++v) printf(" %6.2f", best[v]);
    putchar('\n');
    fflush(stdout);
}

/* Many short calls over blocks covering the set, in shuffled order. */
static void calls(const struct mode *m, int plain, const uint8_t *s, uint8_t *d, size_t set, size_t len,
                  int mixed) {
    size_t stride = ((mixed ? 256 : len) + 127) / 64 * 64, half = set / 2;
    if (stride > half) return;
    size_t cnt = half / stride, min = (2 << 20) / stride + 64;
    if (min > 20000) min = 20000;
    uint32_t *order = malloc((cnt + min) * sizeof *order), *lens = malloc(cnt * sizeof *lens);
    size_t total = visit_order(order, cnt, min), k = 0;
    size_t sample = min < total ? min : total;
    for (size_t i = 0; i < cnt; ++i) lens[i] = mixed ? rnd() % 257 : len;
    double best[NV];
    for (size_t v = 0; v < NV; ++v) best[v] = 1e18;
    for (int r = 0; r < 5; ++r)
        for (size_t i = 0; i < NV; ++i) {
            size_t v = (i + r) % NV;
            if (k + sample > total) k = 0;
            double t0 = now_ns();
            for (size_t c = k; c < k + sample; ++c)
                var[plain][0][v](s + order[c] * stride, d + SKEW + order[c] * stride, lens[order[c]]);
            double ns = (now_ns() - t0) / sample;
            if (ns < best[v]) best[v] = ns;
            k += sample;
        }
    char l[24] = "mixed";
    if (!mixed) snprintf(l, sizeof l, "%zu", len);
    printf("calls %-6s %-6s %7zu %7s %d", loads[plain], m->name, set >> 10, l, SKEW);
    for (size_t v = 0; v < NV; ++v) printf(" %.2f", best[v]);
    putchar('\n');
    fflush(stdout);
    free(order), free(lens);
}

/* Controls: store vs load-only loop, with and without a 1024 B read prefetch (source GB/s). */
static void controls(const char *tag, const struct mode *m, int plain, const uint8_t *s, uint8_t *d,
                     size_t set) {
    const fn f[4] = {var[plain][m->fixed][0], var[plain][m->fixed][R1024], load_only[plain][m->fixed][0],
                     load_only[plain][m->fixed][1]};
    size_t n = set / 2 - 64, seg = set <= (16 << 20) ? n : 8 << 20;
    size_t passes = seg >= (4 << 20) ? 1 : (4 << 20) / seg, at = 0;
    double best[4] = {0};
    /* Evict whatever the previous test left cached, or the first samples of a large set hit it. */
    for (int v = 0; v < 4; ++v) f[v](s, d + SKEW, n);
    for (int r = 0; r < 9; ++r)
        for (int i = 0; i < 4; ++i) {
            int v = (i + r) % 4;
            if (at + seg > n) at = 0;
            double t0 = now_ns();
            for (size_t p = 0; p < passes; ++p) f[v](s + at, d + SKEW + at, seg);
            double rate = (double)seg * passes / (now_ns() - t0);
            if (rate > best[v]) best[v] = rate;
            if (seg < n) at += seg;
        }
    printf("%-6s %-6s %-6s %7zu %.2f %.2f %.2f %.2f\n", tag, loads[plain], m->name, set >> 10, best[0],
           best[1], best[2], best[3]);
    fflush(stdout);
}

static int counter_open(uint32_t type, uint64_t config) {
    struct perf_event_attr a = {.type = type, .size = sizeof a, .config = config,
                                .exclude_kernel = 1, .exclude_hv = 1};
    return syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
}

/* Per 64 B of source: cycles, demand fills into L1 (AMD event 0x43, all sources) and all L1 fills
 * (0x44, demand and prefetch), over repeated passes of one buffer. */
static void counters(const struct mode *m, int plain, const uint8_t *s, uint8_t *d, size_t set) {
    static int fd[3] = {-2};
    if (fd[0] == -2) {
        fd[0] = counter_open(PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES);
        fd[1] = __builtin_cpu_is("amd") ? counter_open(PERF_TYPE_RAW, 0xFF43) : -1;
        fd[2] = __builtin_cpu_is("amd") ? counter_open(PERF_TYPE_RAW, 0xFF44) : -1;
    }
    static const char *which[] = {"none", "r1024", "w1024"};
    const fn f[3] = {var[plain][m->fixed][0], var[plain][m->fixed][R1024], var[plain][m->fixed][W1024]};
    size_t n = set / 2 - 64, passes = (64u << 20) / n + 1;
    for (int v = 0; v < 3; ++v) {
        f[v](s, d + SKEW, n);
        uint64_t c[3];
        for (int e = 0; e < 3; ++e) c[e] = counter_read(fd[e]);
        for (size_t p = 0; p < passes; ++p) f[v](s, d + SKEW, n);
        for (int e = 0; e < 3; ++e) c[e] = counter_read(fd[e]) - c[e];
        double lines = (double)n * passes / 64;
        printf("perf   %-6s %-6s %7zu %s", loads[plain], m->name, set >> 10, which[v]);
        for (int e = 0; e < 3; ++e)
            if (fd[e] < 0) printf(" -");
            else printf(" %.3f", c[e] / lines);
        putchar('\n');
    }
    fflush(stdout);
}

int main(void) {
    verify();
    size_t max = BENCH_SETS[COUNT(BENCH_SETS) - 1];
    uint8_t *s = guarded(max / 2 + 64, NULL), *d = guarded(max / 2 + 4096, NULL);
    memset(d, 0, max / 2 + 4096);
    printf("kind   load   step    set_KB   len off");
    for (size_t v = 0; v < NV; ++v) printf(" %6s", names[v]);
    puts("   (stream: source GB/s; calls: ns/call)");
    for (size_t k = 0; k < COUNT(modes); ++k) {
        const struct mode *m = &modes[k];
        int real = !strcmp(m->name, "u49_64");
        fill(s, max / 2 + 64, m);
        for (int p = 0; p < 2; ++p) {
            for (size_t i = 0; i < COUNT(BENCH_SETS); ++i)
                for (size_t off = 0; off < 2; ++off) {
                    stream(m, p, s, d, BENCH_SETS[i], off, 0);
                    stream(m, p, s, d, BENCH_SETS[i], off, SKEW);
                }
            if (m->fixed || real)
                for (size_t i = 0; i < COUNT(BENCH_SETS); ++i)
                    controls("ctl", m, p, s, d, BENCH_SETS[i]), counters(m, p, s, d, BENCH_SETS[i]);
            if (!real) continue;
            for (size_t l = 0; l <= COUNT(BENCH_LENS); ++l)
                for (size_t i = 0; i < COUNT(BENCH_SETS); ++i)
                    if (l < COUNT(BENCH_LENS)) calls(m, p, s, d, BENCH_SETS[i], BENCH_LENS[l], 0);
                    else calls(m, p, s, d, BENCH_SETS[i], 0, 1);
        }
    }
    /* The same controls on transparent huge pages (2 MB), for sets beyond the 32 MB L3. */
    uint8_t *hs = guarded(max / 2 + 64, NULL), *hd = guarded(max / 2 + 4096, NULL);
    if (madvise(hs, max / 2, MADV_HUGEPAGE) || madvise(hd, max / 2, MADV_HUGEPAGE)) perror("madvise");
    memset(hd, 0, max / 2 + 4096);
    for (size_t k = 0; k < COUNT(modes); ++k) {
        if (!modes[k].fixed && strcmp(modes[k].name, "u49_64")) continue;
        fill(hs, max / 2 + 64, &modes[k]);
        for (int p = 0; p < 2; ++p)
            for (size_t i = 3; i < COUNT(BENCH_SETS); ++i) controls("huge", &modes[k], p, hs, hd, BENCH_SETS[i]);
    }
    char line[128];
    FILE *f = fopen("/proc/self/smaps_rollup", "r");
    while (f && fgets(line, sizeof line, f))
        if (!strncmp(line, "AnonHugePages:", 14)) fputs(line, stdout);
    return 0;
}
