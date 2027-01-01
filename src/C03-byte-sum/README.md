# C03: byte sum with `vpsadbw`, not `vpdpbusd`

**Claim:** sum bytes with `vpsadbw` into 4 accumulators. One accumulator is much slower in L1. Alternating in `vpdpbusd` (against a vector of ones) to use more execution ports gains nothing, and its `u32` lanes can wrap.

**Verdict:** confirmed for 1 vs 4 accumulators, shared ports, and overflow. Smaller differences are not isolated.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
| Name | Accumulators | Instruction |
|---|---|---|
| `sad1`, `sad4`, `sad8` | 1, 4, 8 | `vpsadbw` |
| `dp1`, `dp4`, `dp8` | 1, 4, 8 | `vpdpbusd`, widened to `u64` before combining |
| `alt4`, `alt8` | 4, 8 | alternately `vpsadbw` and `vpdpbusd` |

All use unaligned loads, then a one-accumulator 64 B loop and a masked tail.

## Coverage
- Correctness, against a byte loop: every length 0–1200 at 64 offsets from both a start and an end guard page; lengths within 65 bytes of 4 KB, 64 KB and 1 MB; fills 0x00, 0x7F, 0x80, 0xFF and random.
- Overflow: 200 MB to 2.1 GB of 0xFF (one 1 MB file mapped repeatedly).
- `peak` rows (GB/s): one 8, 16 or 32 KB buffer summed repeatedly, at offset 0 and 1.
- `sum` rows (ns/call): `BENCH_LENS` and mixed 0–256, offsets 0 and 1, `BENCH_SETS` in shuffled order.
- `ports` rows: register-only loops of 8 instructions in 1 or 8 dependency chains.
- Not covered: offsets other than 0 and 1 for speed, aligning the head of a long buffer, XMM/YMM for short inputs, signed bytes, software prefetch, multiple threads, other compilers or flags. On StringZilla's real kernels, [stringzilla/](stringzilla/README.md) (Skylake) adds head alignment and short paths, and [stringzilla-icelake/](stringzilla-icelake/README.md) covers the two-cursor Ice Lake one.

## Baseline
9900X3D, both CPUs, 8–32 KB `peak` rows, GB/s:

| Offset | `sad1` | `sad4` | `sad8` | `dp4` | `alt4` | `alt8` |
|---|---|---|---|---|---|---|
| 0 | 193–270 | 420–533 | 444–556 | 361–414 | 390–456 | 457–550 |
| 1 | 193–251 | 311–345 | 302–340 | 306–343 | 310–343 | 293–344 |

## Causes
- **One accumulator (confirmed):** `vpsadbw` has latency 3 (`sad_c1` 0.33 per cycle) but 2 per cycle with 8 independent chains.
- **Alternating gains no ports (confirmed):** `mix_c8` reaches 2.00 instructions per cycle, the same as `sad_c8`. This shows a shared throughput limit of 2; it does not identify which ports.
- **`vpdpbusd` with 4 accumulators (inferred):** its latency is 4 (`dp_c1` 0.25), and `dp8` closes part of the gap.
- **Overflow (confirmed):** a `u32` lane gains up to 1020 per 64 B block, so one accumulator wraps after about 269 MB of 0xFF and four after about 1.08 GB. Combining with `_mm512_reduce_add_epi32` would wrap the 32-bit total after about 16.8 MB (arithmetic, not tested).
- **Offset 1 (inferred):** every 64 B load splits two cache lines, and all 4- and 8-accumulator variants drop to a similar rate.

## Not isolated
- Why `dp8` and `alt4` still trail `sad8` and `sad4` in some rows.
- Why `sad8` is up to 10% faster than `sad4` on mixed lengths.
- Why `vpdpbusd` variants are slower on short and mixed lengths when the working set exceeds L3 (up to 1.4x).
