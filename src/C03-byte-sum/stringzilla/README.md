# C03 on StringZilla: `sz_bytesum_skylake_` with one accumulator

Observation T2 in [stringzilla-observations.md](../../../tmp/stringzilla-observations.md). This times StringZilla's real kernel against claim [C03](../README.md), so `run_all.sh` does not run it.

**Finding:** StringZilla is slower from about 1 KB to 1 MiB (up to 2.7x), and ties above that. Its aligned head and short-input paths are faster than C03's plain unaligned loop.

**Run:** `./run.sh` (writes `results.local.txt`; the baseline is `results.txt`, StringZilla `10b12748`). `SZ=/path/to/StringZilla` picks another checkout.

## Variants
| Column | Kernel |
|---|---|
| `sz` | `sz_bytesum_skylake_` from the checkout's header |
| `sz4` | its short paths (up to 64 B) and aligned head, then four aligned accumulators at every longer length |
| `sad4` | C03's four unaligned accumulators, no short paths |

## Coverage
- Correctness, against `sz_bytesum_serial_`, between inaccessible pages: lengths 0–1200 at 64 offsets from both ends; within 200 bytes of 4 KB, 64 KB, 1 MiB and 2 MiB; fills 0x00, 0x7F, 0x80, 0xFF and random.
- `peak` rows: one buffer of 128 B to 256 MB summed repeatedly, offsets 0 and 1.
- `sum` rows: as C03, with offsets 0, 1 and random.
- Not covered: Clang, other flags, multiple threads, `sz_bytesum_haswell`.

## Baseline
9900X3D, both CPUs, time ratios (above 1 means the first is slower):

| Case | `sz` / `sz4` | `sz` / `sad4` |
|---|---|---|
| 1–32 B, shuffled | same code | 0.5–1.0 |
| 128–256 B, offset 0, repeated | 1.1–1.2 | 1.3–1.4 |
| 4 KB, offset 0 / 1, repeated | 1.7 / 1.7 | 1.8 / 0.96 |
| 16 KB, offset 0 / 1, repeated | 2.4 / 2.3 | 2.4 / 1.4 |
| 64 KB, shuffled | 1.0–1.4 | 0.9–1.4 |
| 1–256 MB, repeated | 0.96–1.09 | 0.91–1.19 |

`sad4` / `sz4`, the gain from aligning the head:

| Length | Offset 0 | Offset 1 or random |
|---|---|---|
| 64–256 B | 0.7–0.99 | 0.7–1.35 |
| 4–32 KB, repeated | 0.94–0.99 | 1.6–2.0 |
| 4 KB, shuffled | 0.94–1.01 | 1.1–1.6 |
| 64 KB and up | 0.91–1.03 | 0.93–1.11 |

## Causes
- **One accumulator (confirmed in [C03](../README.md)):** latency-bound.
- **Aligned head (inferred):** unaligned 64 B loads each split two cache lines.

## Not isolated
- Why `sz` ties at 1 MiB and above, where it switches to two accumulators and non-temporal loads (probably memory-bound).
- The length-0 cost in large working sets (up to 6x), probably the empty masked load.
