# C12 on StringZilla: a 64 B window in `sz_intersect_icelake`

Observation H8 in [stringzilla-observations.md](../../../tmp/stringzilla-observations.md). This times StringZilla's real routine against claim [C12](../README.md), so `run_all.sh` does not run it.

**Finding:** StringZilla's 4 XMM loads are the right choice. The routine cannot know that keys are adjacent, so a window needs a fit check, and it did not pay even when every batch fit.

**Run:** `./run.sh` (writes `results.local.txt`; the baseline is `results.txt`, StringZilla `10b12748`). `SZ=/path/to/StringZilla` picks another checkout.

## Variants
All are the checkout's `sz_intersect_icelake`; only the two 4-key load blocks differ ([variant.patch](variant.patch)). All fall back to the XMM loads when the keys do not fit.

| Column | Window |
|---|---|
| `xmm` | none (StringZilla) |
| `w64` | masked 64 B load, index built from scalar offsets |
| `w64u` | as `w64`, unmasked unless it would cross a page or the span is empty |
| `w64z` | unmasked, fit check and index built from the 4 views read as one ZMM |

## Coverage
- Correctness: all four return the same pairs and match `sz_intersect_serial`; key counts 1–200, lengths 0–140 and mixtures, tape and accessor layouts, tapes ending at a guard page.
- Speed: ns per key for 16 to 1M keys per side, half of the second side matching; lengths 1–8, 1–16, 16, 1–32, 17–64, 1–16 with 1/64 or 1/8 long, and keys in shuffled order.
- Not covered: Clang, other flags, a caller that guarantees adjacency and length, the heap allocator (an arena is used).

## Baseline
9900X3D, both CPUs, variant / `xmm` time:

| Case | `w64`, `w64u` | `w64z` |
|---|---|---|
| tape, keys up to 16 B (every batch fits) | 1.00–1.07 | 1.05–1.33 |
| tape, 1/8 long or 1–32 B | 0.98–1.04 | 1.01–1.19 |
| 17–64 B, or shuffled keys | 0.98–1.06 | 0.96–1.06 |

## Causes
- **`w64z` slower on large sets (inferred):** it reads as one ZMM the `batch` array just written 16 B at a time, a failed store forward.

## Not isolated
- Why `w64` and `w64u` lose where every batch fits: fit check, index build and register use were not separated.
