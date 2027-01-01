# C03 on StringZilla: `sz_bytesum_icelake_` with two cursors

Observation T3 in [stringzilla-observations.md](../../../tmp/stringzilla-observations.md). This times StringZilla's real kernel against claim [C03](../README.md), so `run_all.sh` does not run it. [C06](../../C06-bytesum-saturate/README.md) had timed only a model of the same shape.

**Finding:** StringZilla is slower from 65 B to about 1 MiB (up to 2.6x), and ties above that. Against `sz_bytesum_skylake_`, it is at most 13% faster (16 KB) and up to 1.36x slower at 128 B–1 KB.

**Run:** `./run.sh` (writes `results.local.txt`; the baseline is `results.txt`, StringZilla `10b12748`). `SZ=/path/to/StringZilla` picks another checkout.

## Variants
The harness is the [Skylake one](../stringzilla/README.md), built with `ICELAKE`. `sz` is `sz_bytesum_icelake_`; `sz4` and `sad4` are as there. Short paths up to 64 B are the same code as Skylake's.

## Coverage
- As the Skylake one. Both runs passed against `sz_bytesum_serial_`.
- Limits and large 0xFF inputs: `sz_check.c` in [C06](../../C06-bytesum-saturate/README.md), passed again at `10b12748`.
- Not covered: Clang, other flags, multiple threads.

## Baseline
9900X3D, both CPUs, time ratios (above 1 means the first is slower):

| Case | `sz` / `sz4` | `sz` / `sad4` |
|---|---|---|
| 128–512 B, offset 0, repeated | 1.35–1.5 | 1.6–1.85 |
| 4 KB, offset 0 / 1, repeated | 1.6–1.7 / 1.5 | 1.7–1.8 / 0.89 |
| 16 KB, offset 0 / 1, repeated | 2.0 / 2.0 | 2.0 / 1.2 |
| 32 KB, offset 0 / 1, repeated | 2.6 / 2.6 | 2.6 / 1.6 |
| 64 KB, shuffled | 0.95–1.4 | 0.86–1.34 |
| 1–256 MB, repeated | 0.94–1.07 | 0.92–1.07 |

## Causes
- **Two accumulators (inferred):** latency-bound. Half the data goes through `vpdpbusds`, which has latency 4 ([C06](../../C06-bytesum-saturate/README.md)).

## Not isolated
- The two-direction traversal apart from the accumulator count.
