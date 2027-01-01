# C07: reverse search, and what a restarted find-first call costs

**Claim:** scanning backwards is as fast as forwards without software prefetch; draining a mask from the top is slower than `tzcnt`/`blsr`. Restarting a find-first call is expensive, but rebuilding broadcast filters in each call is not the reason. Building the bitmap from a byte list in each call does cost.

**Verdict:** timings confirmed. Causes of the drain, restart and byte-list costs are inferred.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
| Name | What |
|---|---|
| `fwd1`/`rev1`, `fwd4`/`rev4` | `vpcmpeqb` byte search, 1x or 4x unrolled; the reverse one takes the top bit with `lzcnt` |
| `fwd4al`/`rev4al` | one unaligned load at the starting end, then aligned loads |
| `rev4pf` | `rev4` plus `prefetcht0` 4 KB behind |
| `fwd_drain`, `rev_bzhi`, `rev_xor` | find-all; remove the bit with `blsr`, `bzhi` or `xor` |
| `rev_flip` | find-all; `vpermb` reverses the block, then `tzcnt`/`blsr` |
| `rev_restart` | `rev1` called again after each hit |
| `nib_*`, `bm_*` | byte set `"&'<>`; two-table nibble filter (two `vpcompressb` to build) or `vpermb` bitmap (one broadcast) |
| `*_rebuild`, `*_prepared` | opaque call that builds its filter, or reads the caller's |
| `list_rebuild` | opaque call that builds the 256-bit bitmap from 5 bytes, then broadcasts it |
| `bm_inline`, `drain_*` | restart with the filter in a register; one pass draining each mask |

## Coverage
- Correctness, against byte loops: single-byte kernels at lengths 0–600 and 64 offsets from both guard pages, 4000–4200, every match position up to 600 with one or two matches, needles 0x00, 0x7F, 0x80, 0xFF. Byte sets: 48 sets, lengths 0–260 and 4000–4070.
- `peak`: full scan with no hit, `BENCH_SETS`, offsets 0 and 1.
- `find`: `BENCH_LENS` and mixed 0–256, offsets 0 and 1, hit early, middle, late (in scan order) or absent, `BENCH_SETS`.
- `all`: hits every 1, 5, 16, 64, 256 bytes on average, 16 KB chunks, `BENCH_SETS`.
- `set`: the same densities and no hit, 16 KB chunks; strings of 1, 8, 16, 64, 65, 256 B; offsets 0 and 1, `BENCH_SETS`.
- Not covered: reverse substring or byte-set search, writing positions in descending order with `vpcompressb`, offsets other than 0 and 1 for speed, cold instruction or constant caches, filters larger than 256 bits, other compilers, multiple threads.

## Baseline
9900X3D, both CPUs.

- Full scan, `rev4`/`fwd4` rate: 1.00–1.02 (geometric mean). L1: about 355 GB/s, against 220–240 without unrolling.
- Find-first, `rev1`/`fwd1` time over all rows: 1.09–1.11.
- Above 256 B, `rev4al`/`rev4` time has geometric mean 0.81–0.83 (10th percentile about 0.5).

Find-all, ns per 64 B in L1, by mean bytes per hit:

| Variant | 1 | 5 | 16 | 64 | 256 |
|---|---|---|---|---|---|
| `fwd_drain` | 24 | 5.0 | 1.9 | 0.79 | 0.43 |
| `rev_bzhi` | 35 | 6.9 | 2.2 | 0.90 | 0.77 |
| `rev_xor` | 46 | 8.4 | 2.5 | 0.96 | 0.77 |
| `rev_flip` | 22 | 6.3 | 2.8 | 1.35 | 0.92 |
| `rev_restart` | 244 | 49 | 15 | 3.8 | 1.28 |

Byte sets in L1, ns:

| | `bm_rebuild` | `bm_prepared` | `list_rebuild` | `bm_inline` | `drain_bm` |
|---|---|---|---|---|---|
| per hit, every 1–64 B | 5.0–5.2 | 5.0–5.2 | 8.4–8.8 | 4.8–5.1 | 0.4–1.0 |
| per string of 1–16 B, no hit | 2.7–2.8 | 2.7–2.8 | 9.4–9.7 | 1.8–1.9 | 1.8–1.9 |

`nib_rebuild` and `nib_prepared` also differ by under 5% in these rows.

## Causes
- **Top-down drain (inferred):** the next mask needs `lzcnt` then `bzhi`, two dependent instructions against one `blsr`. Flipping the block restores `blsr` and dense speed, but adds per-block work.
- **Restart (inferred):** each call's start address depends on the previous `tzcnt`, so calls cannot overlap, and each rescans bytes already compared.
- **Broadcast filters are free here (inferred):** they do not depend on the previous hit, so they can run during that wait.
- **Byte list (inferred):** byte-wide writes to the bitmap followed by a 32-byte load, a likely store-forwarding stall. Counters not read.

## Not isolated
- Why some 64–256 B reverse rows are 10–40% slower than forward.
- Software prefetch in DRAM: 0.83–1.03x between runs. The check was first `<= 1.02`, failed once at 1.03, and now only rules out a gain above 5%.
