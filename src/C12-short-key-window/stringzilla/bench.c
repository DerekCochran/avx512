/* H8: StringZilla's sz_intersect_icelake vs the same routine loading 4 short keys with one 64 B window. */
#include <stringzilla/intersect/serial.h>
#include "bench.h"

typedef sz_status_t (*fn)(sz_strings_view_t const *, sz_strings_view_t const *, sz_size_t *, sz_size_t *, sz_size_t *,
                          sz_allocator_t *);
#define DECLARE(name)                                                                                             \
    sz_status_t name(sz_strings_view_t const *, sz_strings_view_t const *, sz_size_t *, sz_size_t *, sz_size_t *, \
                     sz_allocator_t *)
DECLARE(sz_xmm);
DECLARE(sz_w64);
DECLARE(sz_w64u);
DECLARE(sz_w64z);
static const fn fns[] = {sz_xmm, sz_w64, sz_w64u, sz_w64z};
#define NF 4

/* One preallocated block, so timings exclude the heap and page faults. */
static uint8_t *arena;
static void *arena_allocate(sz_size_t bytes, void *handle, sz_stream_t stream) {
    (void)bytes, (void)handle, (void)stream;
    return arena;
}
static void arena_free(void *p, sz_size_t bytes, void *handle, sz_stream_t stream) {
    (void)p, (void)bytes, (void)handle, (void)stream;
}
static sz_allocator_t allocator = {arena_allocate, 0, arena_free, 0};

typedef struct {
    const char *name;
    int lo, hi;
    int long_one_in; /* 0: never; else 1 key in this many is 40..64 B */
    int scattered;   /* accessor views in shuffled order instead of a tape */
} dist_t;

typedef struct {
    sz_strings_view_t strings;
    sz_u64_t *offsets;
    sz_string_view_t *views;
} set_t;

static size_t draw_length(dist_t d) {
    if (d.long_one_in && rnd() % d.long_one_in == 0) return 40 + rnd() % 25;
    return d.lo + rnd() % (d.hi - d.lo + 1);
}

/* Fills `s` with `n` keys at `*at`; half copy a key of `from`, when given. */
static void make_set(set_t *s, size_t n, dist_t d, uint8_t **at, const set_t *from) {
    s->offsets = malloc((n + 1) * sizeof *s->offsets);
    s->views = malloc((n + 1) * sizeof *s->views);
    uint8_t *data = *at;
    size_t used = 0;
    for (size_t i = 0; i < n; ++i) {
        s->offsets[i] = used;
        if (from && rnd() % 2) {
            size_t j = rnd() % from->strings.count;
            size_t len = from->views[j].length;
            memcpy(data + used, from->views[j].start, len);
            s->views[i] = (sz_string_view_t) {(sz_cptr_t)(data + used), len};
        }
        else {
            size_t len = draw_length(d);
            for (size_t k = 0; k < len; ++k) data[used + k] = rnd();
            s->views[i] = (sz_string_view_t) {(sz_cptr_t)(data + used), len};
        }
        used += s->views[i].length;
    }
    s->offsets[n] = used;
    *at = data + used;
    s->strings.count = n;
    if (d.scattered) {
        for (size_t i = n; i > 1; --i) {
            size_t j = rnd() % i;
            sz_string_view_t t = s->views[i - 1];
            s->views[i - 1] = s->views[j], s->views[j] = t;
        }
        sz_strings_from_string_views(s->views, n, &s->strings);
    }
    else {
        s->strings.layout = sz_strings_u64_tape_k;
        s->strings.data.u64_tape.data = (sz_cptr_t)data;
        s->strings.data.u64_tape.offsets = s->offsets;
    }
}

static void free_set(set_t *s) { free(s->offsets), free(s->views); }

static unsigned long long cases;

static sz_string_view_t view_of(const set_t *s, size_t i) {
    sz_string_view_t v;
    sz_strings_get_(&s->strings, &i, 1, &v);
    return v;
}

static void check(const set_t *a, const set_t *b) {
    size_t n = a->strings.count < b->strings.count ? a->strings.count : b->strings.count;
    static sz_size_t pa[NF + 1][1024], pb[NF + 1][1024];
    sz_size_t count[NF + 1];
    for (int v = 0; v < NF; ++v) fns[v](&a->strings, &b->strings, &count[v], pa[v], pb[v], &allocator);
    sz_intersect_serial(&a->strings, &b->strings, 0, &count[NF], pa[NF], pb[NF], &allocator, 0);
    for (int v = 0; v < NF; ++v) {
        int bad = count[v] != count[NF] || count[v] > n ||
                  memcmp(pa[v], pa[0], count[v] * sizeof **pa) || memcmp(pb[v], pb[0], count[v] * sizeof **pb);
        for (size_t i = 0; !bad && i < count[v]; ++i) {
            sz_string_view_t x = view_of(a, pa[v][i]), y = view_of(b, pb[v][i]);
            bad = x.length != y.length || memcmp(x.start, y.start, x.length);
        }
        if (bad) {
            printf("FAIL: variant %d, %zu x %zu keys, count %zu want %zu\n", v, (size_t)a->strings.count,
                   (size_t)b->strings.count, (size_t)count[v], (size_t)count[NF]);
            exit(1);
        }
    }
    ++cases;
}

static void verify(void) {
    size_t usable;
    uint8_t *data = guarded(1 << 16, &usable);
    static const size_t counts[] = {1, 2, 3, 4, 5, 7, 8, 9, 63, 64, 65, 127, 129, 200};
    for (int scattered = 0; scattered < 2; ++scattered)
        for (size_t c = 0; c < COUNT(counts); ++c)
            for (int len = 0; len <= 140; ++len)
                for (int mixed = 0; mixed < 2; ++mixed) {
                    dist_t d = {"", mixed ? 0 : len, len, len % 5 == 0 ? 8 : 0, scattered};
                    set_t a, b;
                    uint8_t *at = data + len % 64;
                    make_set(&a, counts[c], d, &at, 0);
                    make_set(&b, counts[c] + mixed * 3, d, &at, &a);
                    /* Once more with the last byte against the guard page. */
                    size_t bytes = at - data;
                    check(&a, &b);
                    if (!scattered) {
                        uint8_t *end = data + usable - bytes;
                        memmove(end, data, bytes);
                        a.strings.data.u64_tape.data += end - data, b.strings.data.u64_tape.data += end - data;
                        check(&a, &b);
                    }
                    free_set(&a), free_set(&b);
                }
    printf("PASS: %llu scalar checks\n", cases);
}

#define MAX_PAIRS 4096

static void bench(dist_t d, size_t n) {
    size_t pairs = (1 << 16) / n;
    if (pairs < 1) pairs = 1;
    if (pairs > MAX_PAIRS) pairs = MAX_PAIRS;
    static set_t a[MAX_PAIRS], b[MAX_PAIRS];
    uint8_t *data = malloc(pairs * 2 * n * 66 + 4096), *at = data;
    for (size_t p = 0; p < pairs; ++p) {
        make_set(&a[p], n, d, &at, 0);
        make_set(&b[p], n, d, &at, &a[p]);
    }
    /* Share of 4-key batches that fit one window, grouped as the routine does. */
    size_t batches = 0, fit = 0;
    for (size_t p = 0; p < pairs; ++p) {
        sz_string_view_t batch[4];
        int filled = 0;
        for (size_t i = 0; i < n; ++i) {
            sz_string_view_t v = view_of(&a[p], i);
            if (v.length > 16) continue;
            batch[filled++] = v;
            if (filled < 4) continue;
            int ok = 1;
            for (int k = 0; k < 4; ++k)
                ok &= batch[k].start >= batch[0].start && batch[k].start - batch[0].start < 64 &&
                      batch[k].start - batch[0].start + batch[k].length <= 64;
            ++batches, fit += ok, filled = 0;
        }
    }

    sz_size_t *pa = malloc(n * sizeof *pa), *pb = malloc(n * sizeof *pb);
    static uint32_t order[1 << 17];
    size_t m = visit_order(order, pairs, 1);
    size_t reps = (1 << 19) / (n * m);
    if (reps < 1) reps = 1;
    double best[NF] = {1e30, 1e30, 1e30, 1e30};
    volatile sz_size_t sink = 0;
    for (int round = 0; round < 9; ++round)
        for (int v = 0; v < NF; ++v) {
            sz_size_t count;
            double t0 = now_ns();
            for (size_t r = 0; r < reps; ++r)
                for (size_t i = 0; i < m; ++i) {
                    fns[v](&a[order[i]].strings, &b[order[i]].strings, &count, pa, pb, &allocator);
                    sink += count;
                }
            double t = (now_ns() - t0) / (reps * m * 2 * n);
            if (t < best[v]) best[v] = t;
        }
    printf("time %-14s %8zu %4.0f%% %8.2f %8.2f %8.2f %8.2f   %.2f %.2f %.2f\n", d.name, n,
           batches ? 100.0 * fit / batches : 0.0, best[0], best[1], best[2], best[3], best[1] / best[0],
           best[2] / best[0], best[3] / best[0]);
    for (size_t p = 0; p < pairs; ++p) free_set(&a[p]), free_set(&b[p]);
    free(data), free(pa), free(pb);
}

int main(void) {
    arena = aligned_alloc(64, (size_t)1 << 28);
    memset(arena, 0, (size_t)1 << 28);
    printf("StringZilla: %s\n", SZ_REV);
    verify();
    static const dist_t dists[] = {
        {"1..8", 1, 8, 0, 0},          {"1..16", 1, 16, 0, 0},         {"16", 16, 16, 0, 0},
        {"1..16,1/64long", 1, 16, 64, 0}, {"1..16,1/8long", 1, 16, 8, 0}, {"1..32", 1, 32, 0, 0},
        {"17..64", 17, 64, 0, 0},      {"1..16,scatter", 1, 16, 0, 1},
    };
    static const size_t counts[] = {16, 256, 4096, 65536, 1 << 20};
    puts("kind dist             keys  fit      xmm      w64     w64u     w64z  (ns/key)  w64/xmm w64u/xmm w64z/xmm");
    for (size_t d = 0; d < COUNT(dists); ++d)
        for (size_t c = 0; c < COUNT(counts); ++c) bench(dists[d], counts[c]);
    return 0;
}
