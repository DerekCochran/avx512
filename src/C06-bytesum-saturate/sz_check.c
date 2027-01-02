/* Manual check of StringZilla's public sz_bytesum_icelake (not part of run.sh):
 * From this directory: sh ../common/check_cpu.sh avx512f avx512vl avx512bw avx512dq \
 * avx512vbmi avx512vnni bmi bmi2 aes vaes sha && gcc-15 -O3 -march=native \
 * -D_GNU_SOURCE -I../common -I$SZ/include -I$SZ/c sz_check.c && ./a.out */
#include <stringzilla/hash/icelake.h>
#include "bench.h"

static unsigned long long cases;

static void expect(const uint8_t *p, size_t n, uint64_t want) {
    sz_u64_t got;
    sz_bytesum_icelake((sz_cptr_t)p, n, &got, NULL);
    if (got != want) printf("FAIL len %zu align %zu got %llu\n", n, (size_t)p & 63, (unsigned long long)got), exit(1);
    ++cases;
}

static void scalar(const uint8_t *p, size_t n) {
    uint64_t want = 0;
    for (size_t i = 0; i < n; ++i) want += p[i];
    expect(p, n, want);
}

int main(void) {
    const size_t mib = 1 << 20;
    size_t usable;
    uint8_t *b = guarded(3 * mib, &usable), *end = b + usable;
    static const int fills[] = {0x00, 0x7F, 0x80, 0xFF, -1};
    for (size_t f = 0; f < COUNT(fills); ++f) {
        for (size_t i = 0; i < usable; ++i) b[i] = fills[f] < 0 ? (int)(rnd() & 255) : fills[f];
        for (size_t n = 0; n <= 1200; ++n)
            for (size_t a = 0; a < 64; ++a) scalar(b + a, n), scalar(end - n - a, n);
        for (size_t n = mib - 200; n <= mib + 200; ++n) scalar(b + (n & 63), n), scalar(end - n, n);
        for (size_t a = 0; a < 64; ++a)
            for (size_t n = mib - 1; n <= mib + 1; ++n) scalar(b + a, n), scalar(end - n - a, n);
    }

    const size_t total = 4200 * mib;
    int f = memfd_create("ff", 0);
    uint8_t *fill = malloc(mib);
    memset(fill, 0xFF, mib);
    if (f < 0 || write(f, fill, mib) != (ssize_t)mib) perror("memfd"), exit(1);
    uint8_t *p = mmap(NULL, total, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) perror("mmap"), exit(1);
    for (size_t at = 0; at < total; at += mib)
        if (mmap(p + at, mib, PROT_READ, MAP_SHARED | MAP_FIXED, f, 0) == MAP_FAILED) perror("mmap"), exit(1);
    static const size_t mb[] = {1, 2, 16, 17, 128, 129, 257, 258, 513, 514, 1028, 1029, 2056, 4112, 4113};
    for (size_t i = 0; i < COUNT(mb); ++i)
        for (size_t d = 0; d < 3; ++d) {
            size_t n = mb[i] * mib + d * 63 - 63;
            expect(p + 1, n, 255 * (uint64_t)n);
        }
    printf("PASS: sz_bytesum_icelake matches on %llu cases\n", cases);
}
