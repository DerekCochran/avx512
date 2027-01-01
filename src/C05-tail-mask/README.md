# C05: tail masking and chained compares in the substring filter

**Claim:** In the masked tail, `compare & valid` is exactly as correct and as fast as `_mm512_mask_cmpeq_epi8_mask(valid, ...)`. Chaining the byte compares through `mask_cmpeq` does not lose to independent compares plus `kand` in a find loop.

**Verdict:** Tail: confirmed. "Chaining loses": refuted for this 3-compare find loop and for 3- and 4-compare counting loops in L1/L2.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
3-byte filter (needle bytes 0, n/2, n-1), masked verify, find-first. Names are `main loop`_`tail`:
- main `ind`: 3 `cmpeq` + 2 `kand`; `ch`: `cmpeq`, `mask_cmpeq`, `mask_cmpeq`.
- tail `and`: 3 `cmpeq` + `kand`, then `& valid` (gcc does the last AND in a GPR); `each`: 3 `mask_cmpeq(valid)` + `kand`; `chain`: `valid` threaded through 3 `mask_cmpeq`.

gcc-14 keeps these forms distinct (checked with `objdump`). All tails use masked loads.

## Coverage
- 5.8 M guarded cases against a byte-by-byte reference: haystack lengths 0-300 (every tail length 0-63), needle lengths 1-140, offsets 0-63 and flush with the guard page, every match position (haystack up to n+200), constant fills and random {0x00, 0x7F, 0x80} input with many matches, needles using 0x00/0x7F/0x80/0xFF.
- NUL cases: needle completed only by zero-fill at or past the end; NUL filter bytes with a real occurrence in readable memory straddling or after the end.
- Speed: tail lengths 9/24/40/70, `BENCH_LENS`, mixed 0-256, `BENCH_SETS`, absent/early/middle/late hits, offset 1 in L1, both CCDs.
- Not covered: AVX2/VL forms, tails with other offsets or >3 compares, dense candidates (verification cost), heavier loop bodies, unrolled find loops, compilers other than gcc-14, reverse search.

### Correctness argument
- `mask_cmpeq(valid, x, y)` is by definition `valid & cmpeq(x, y)`, so the forms give identical masks.
- The mask is needed only before a candidate is verified. Control with no mask (`unmasked`): with all three filter bytes NUL it is wrong in 281/297 cases; with a non-NUL first filter byte it is never wrong, since that lane's zero-fill cannot match. Any NUL in the needle is therefore not enough to fail; all filter bytes must be NUL.

## Baseline
CPU 2 / CPU 8:
- Tail only (haystack 9-70 B, geomean): `each`/`and` 0.99-1.00; chained tail/`and` 1.00-1.01 absent, 1.03 / 1.04 late hit (L1).
- Find loop, 1-4 KB in L1: `ch`/`ind` time 0.91 absent, 0.83 late hit. DRAM: about even.
- Counting loop, L1 GB/s, independent vs chained (CPU 2): 3 compares 99.5 vs 114 (4x unrolled 111 vs 123); 4 compares 75.6 vs 76.3 (80 vs 84). The 3-compare gain was 1.14-1.23x over two runs.
- **Limit:** counting loop beyond L3 on CPU 8, chaining was 5-14% slower. CPU 2 DRAM rows are not stable.
- Register-only: `vpcmpeqb` into `k` 2 per cycle with or without a mask; chained through the mask 0.17 per cycle (6 cycles each).

## Causes
- Tail forms equal: same masks; masked and unmasked compares have the same throughput (confirmed by the register loop). The small chained-tail cost on a hit is inferred to be compare latency in series.
- Chaining not slower in cache: loop iterations do not depend on each other, so the chain's latency overlaps (inferred). The 3-compare gain is inferred to be the two fewer `kand`; not isolated.

## Not isolated
- DRAM slowdown with chaining.
