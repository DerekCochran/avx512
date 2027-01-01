# C10 on StringZilla: a gathered constant in the line-break kernel

Observation U6 in [stringzilla-observations.md](../../../tmp/stringzilla-observations.md). This times StringZilla's real kernel next to claim [C10](../README.md), so `run_all.sh` does not run it.

**Finding:** StringZilla is slower on malformed UTF-8: any window with an invalid byte gathers the U+FFFD table entry 64 times. With one bad byte in 16, broadcasting that one byte takes 0.86–0.98x the time; the gain fades as bad bytes get rarer. Its other gathers are not covered here.

**Run:** `./run.sh` (writes `results.local.txt`; the baseline is `results.txt`, StringZilla `10b12748`). `SZ=/path/to/StringZilla` picks another checkout.

## Variants
`gather` is `sz_utf8_linebreaks_icelake` from the checkout. `const` is the same header with [variant.patch](variant.patch): one table byte, broadcast.

## Coverage
- Correctness: the two agree on every input; both match `sz_utf8_linebreaks_serial` on valid text; lengths 0–400 at several offsets and against a guard page, 32 KB, capacities below the segment count, random and extreme bytes.
- Speed: ASCII, Cyrillic, CJK and emoji with no invalid bytes or one per 16, 64, 256 or 4096 bytes on average; 64 B to 64 KB, and a 16 MB set.
- Not covered: Clang, other flags, the gathers that run on valid text.

## Baseline
9900X3D, both CPUs, `const` / `gather` time:

| Invalid bytes | 64 B calls | 1 KB and up |
|---|---|---|
| 1 in 16 | 0.86–0.93 | 0.93–0.98 |
| 1 in 64 | 0.89–1.01 | 0.95–0.99 |
| none (branch never runs) | 0.94–1.00 | 0.96–1.03 |

## Causes
- **Removed gathers (inferred):** the gain grows with the share of windows holding an invalid byte.
- **Shift with no invalid bytes (confirmed from asm that code generation differs):** 4 `vpgatherdd` instead of 8, and 1126 stack references instead of 1256 in the whole function.

## Not isolated
- How much of each ratio is code generation and how much is the removed gathers.
