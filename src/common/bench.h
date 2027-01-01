/* Shared timing, RNG and branch-miss counter for claim benchmarks. */
#include <linux/perf_event.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

static uint64_t rng = 88172645463325252ULL;
static inline uint64_t rnd(void) { rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17; return rng; }

static inline double now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e9 + t.tv_nsec;
}

/* User-space branch mispredictions; -1 if the kernel refuses (needs perf_event_paranoid <= 2). */
static inline int branch_miss_open(void) {
    struct perf_event_attr a;
    memset(&a, 0, sizeof a);
    a.size = sizeof a;
    a.type = PERF_TYPE_HARDWARE;
    a.config = PERF_COUNT_HW_BRANCH_MISSES;
    a.exclude_kernel = 1;
    a.exclude_hv = 1;
    return syscall(SYS_perf_event_open, &a, 0, -1, -1, 0);
}

static inline uint64_t counter_read(int fd) {
    uint64_t v = 0;
    if (fd >= 0 && read(fd, &v, sizeof v) != sizeof v) v = 0;
    return v;
}

/* Page-aligned buffer with an inaccessible page on each side, so any over-read faults.
 * `*usable` is `bytes` rounded up to whole pages: buffer + *usable is the guard. */
static inline uint8_t *guarded(size_t bytes, size_t *usable) {
    size_t page = sysconf(_SC_PAGESIZE), n = (bytes + page - 1) / page * page;
    uint8_t *p = mmap(NULL, n + 2 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED || mprotect(p, page, PROT_NONE) || mprotect(p + page + n, page, PROT_NONE))
        perror("guarded"), exit(1);
    if (usable) *usable = n;
    return p + page;
}

/* Lengths around vector and page boundaries; every claim should time these. */
static const size_t BENCH_LENS[] = {0, 1, 8, 15, 16, 17, 32, 63, 64, 65, 128, 129, 256, 1024, 4096, 65536, 1 << 20};
/* L1, L2, L3 of both CCDs, L3 of the V-Cache CCD only, DRAM. */
static const size_t BENCH_SETS[] = {16 << 10, 512 << 10, 16 << 20, 64 << 20, 256 << 20};
#define COUNT(x) (sizeof(x) / sizeof *(x))

/* Visit order: back-to-back shuffles of 0..cnt-1, at least `min` long. One pass over it touches
 * the whole working set, and it is too long for the branch predictor to learn. */
static inline size_t visit_order(uint32_t *order, size_t cnt, size_t min) {
    size_t m = 0;
    do {
        for (size_t i = 0; i < cnt; ++i) order[m + i] = i;
        for (size_t i = cnt - 1; i > 0; --i) {
            size_t j = rnd() % (i + 1);
            uint32_t t = order[m + i];
            order[m + i] = order[m + j], order[m + j] = t;
        }
        m += cnt;
    } while (m < min);
    return m;
}
