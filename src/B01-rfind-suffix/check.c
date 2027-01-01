/* B01: sz_rfind for needles over 256 bytes must not skip overlapping suffix matches.
 * Tests the real StringZilla kernels against a byte-by-byte reverse search; see run.sh. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <stringzilla/find.h>

typedef sz_status_t (*rfind_t)(sz_cptr_t, sz_size_t, sz_cptr_t, sz_size_t, sz_cptr_t *, sz_stream_t);
static struct {
    char const *name;
    rfind_t find;
    long failures;
    long short_failures; /* Needles of 256 bytes or less, which never reach the B01 code path */
    size_t short_needle, short_haystack;
} kernels[] = {{.name = "serial", .find = sz_rfind_serial},
               {.name = "westmere", .find = sz_rfind_westmere},
               {.name = "haswell", .find = sz_rfind_haswell},
               {.name = "skylake", .find = sz_rfind_skylake}};
enum { kernels_count = 4, area = 1 << 16 };
static long cases;
static char *hay_area, *needle_area;

/* Returns `area` writable bytes with an inaccessible page on both sides, so stray accesses fault. */
static char *guarded(void) {
    char *p = mmap(NULL, area + 8192, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED || mprotect(p + 4096, area, PROT_READ | PROT_WRITE)) exit(2);
    return p + 4096;
}

static long find_with(int kernel, char const *h, size_t hl, char const *n, size_t nl) {
    sz_cptr_t got = NULL;
    if (kernels[kernel].find(h, hl, n, nl, &got, NULL) != sz_success_k) exit(2);
    return got ? (long)(got - h) : -1;
}

/* `shift` < 0 places both buffers against the trailing guard, otherwise `shift` bytes after the leading one. */
static void check(char const *h, size_t hl, char const *n, size_t nl, int shift) {
    long expected = -1;
    for (size_t i = hl >= nl ? hl - nl + 1 : 0; i--;)
        if (!memcmp(h + i, n, nl)) {
            expected = (long)i;
            break;
        }
    char *hc = shift < 0 ? hay_area + area - hl : hay_area + shift;
    char *nc = shift < 0 ? needle_area + area - nl : needle_area + shift;
    memcpy(hc, h, hl), memcpy(nc, n, nl);
    for (int k = 0; k < kernels_count; ++k)
        if (find_with(k, hc, hl, nc, nl) != expected) {
            ++kernels[k].failures;
            if (nl <= 256 && !kernels[k].short_failures++)
                kernels[k].short_needle = nl, kernels[k].short_haystack = hl;
        }
    ++cases;
}

int main(void) {
    static char h[5000], n[1200];
    hay_area = guarded(), needle_area = guarded();
    setvbuf(stdout, NULL, _IONBF, 0); /* Keep the output if a kernel crashes */

    /* The reported case: 'b' + 299 * 'a', searched in the same bytes followed by one more 'a'. */
    memset(n, 'a', 300), n[0] = 'b';
    memcpy(hay_area, n, 300), hay_area[300] = 'a';
    for (int k = 0; k < kernels_count; ++k)
        printf("repro %-8s expected 0, got %ld\n", kernels[k].name, find_with(k, hay_area, 301, n, 300));

    /* Every match position, with overlapping false suffix hits, for special byte pairs. */
    static unsigned char const bytes[][2] = {{'b', 'a'}, {0x00, 0x7F}, {0x7F, 0x80}, {0x80, 0xFF}, {0xFF, 0x00}};
    static size_t const needle_lengths[] = {255, 256, 257, 258, 259, 300, 513};
    for (size_t p = 0; p != sizeof(bytes) / sizeof(bytes[0]); ++p)
        for (size_t j = 0; j != sizeof(needle_lengths) / sizeof(needle_lengths[0]); ++j) {
            size_t nl = needle_lengths[j];
            memset(n, bytes[p][1], nl), n[0] = bytes[p][0];
            for (size_t hl = nl; hl <= nl + 140; ++hl)
                for (size_t at = 0; at + nl <= hl; ++at) {
                    memset(h, bytes[p][1], hl), h[at] = bytes[p][0];
                    check(h, hl, n, nl, (int)(at % 65) - 1);
                    if (at > 70) h[3] = bytes[p][0], check(h, hl, n, nl, -1); /* Two matches */
                    h[at] = bytes[p][1], h[3] = bytes[p][1];
                    check(h, hl, n, nl, -1); /* No match */
                }
        }

    /* Haystack lengths past twice the vector width, all alignments, every short-needle kernel. */
    for (size_t nl = 1; nl <= 10; ++nl)
        for (size_t hl = 0; hl <= 200; ++hl)
            for (int shift = -1; shift < 64; ++shift) {
                memset(n, 'a', nl), n[0] = 'b';
                memset(h, 'a', hl);
                if (hl) h[(shift + 1) % hl] = 'b';
                check(h, hl, n, nl, shift);
            }

    /* Random periodic inputs, mostly around the 256-byte split. */
    srand(1);
    for (int iter = 0; iter < 200000; ++iter) {
        size_t nl = iter % 3 == 0 ? 1 + rand() % 12 : 250 + rand() % (iter % 3 == 1 ? 20 : 600);
        size_t hl = nl + rand() % (iter % 2 ? 8 : 900);
        if (iter % 17 == 0) hl = nl - 1;
        int period = 1 + rand() % 3;
        for (size_t i = 0; i < hl; ++i) h[i] = 'a' + (i % period);
        for (size_t i = 0; i < nl; ++i) n[i] = 'a' + (i % period);
        for (int m = rand() % 3; m--;) n[rand() % (rand() % 2 ? nl : 1 + nl / 50)] = 'b';
        if (hl >= nl && rand() % 2) memcpy(h + (rand() % 2 ? 0 : rand() % (hl - nl + 1)), n, nl);
        for (int m = rand() % 3; m-- && hl;) h[rand() % hl] = 'a' + rand() % 3;
        check(h, hl, n, nl, rand() % 65 - 1);
    }

    long failures = 0;
    for (int k = 0; k < kernels_count; ++k) {
        printf("check %-8s %ld / %ld mismatches, %ld with needles <= 256", kernels[k].name, kernels[k].failures,
               cases, kernels[k].short_failures);
        if (kernels[k].short_failures)
            printf(" (first: needle %zu, haystack %zu)", kernels[k].short_needle, kernels[k].short_haystack);
        puts("");
        failures += kernels[k].failures;
    }
    puts(failures ? "FAIL" : "PASS: matches scalar reference");
    return failures != 0;
}
