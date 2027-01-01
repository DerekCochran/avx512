# C09: software prefetch in a variable-advance transcoding loop

**Claim under test:** "no software prefetch in sequential loops" (so far measured on pair and Teddy scans) also holds for a load, transform, store loop whose advance depends on the data, such as a UTF-8 case fold.

**Verdict:** it depends on the load.
- With `_mm512_maskz_loadu_epi8` and a runtime mask on every iteration, **refuted**: one read prefetch gains 20–26% in L2/L3 and 2–2.5x in DRAM for 49–64 B steps.
- With `_mm512_loadu_si512` for full windows, it holds within 4% for 49–64 B steps, except in L2 (+7–11%). That loop without prefetch is also faster than the masked loop with it. Short 8–23 B steps still gain 7–32%.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Loop
Classify a 64 B source window, add 32 to ASCII upper case, store 64 B, then advance source and destination by the same amount.

| Mode | Advance |
|---|---|
| `const` | 64 B, known to the compiler (a carry mask handles lead bytes) |
| `s64` | data-dependent, 64 in this data |
| `u49_64`, `u8_23`, `u1_8` | data-dependent, that range |

`masked` uses a masked load every iteration; `plain` masks only the tail.

## Variants
`none` and `none2` (A/A control); `sz4` (StringZilla's four prefetches, T0 and T1); `r256`–`r4096` (one T0 read prefetch that far ahead); `w512`–`w4096` (one write prefetch); `rw1024` (both).

## Coverage
- Correctness, against a scalar reference: lengths 0–300 at 64 alignments from a start and an end guard page, `BENCH_LENS` ±2, several fill bytes, and markers at every position.
- `stream` rows (source GB/s): 16 KB, 512 KB, 16 MB, 64 MB and 256 MB total (half source, half destination); source offsets 0 and 1; destination at the same 4 KB offset as the source or 2112 B off it.
- `calls` rows (ns/call): short and long strings from `BENCH_LENS` and mixed, in 16 KB, 16 MB and 256 MB sets.
- `ctl`, `huge`, `perf` rows: load-only loops, huge pages, cycles and L1 fills per 64 B.
- Not covered: expanding or contracting output (destination advance different from source), masked loads of other element or vector widths, non-temporal prefetch or stores, multiple threads, other compilers or CPUs.

## Baseline
9900X3D, source GB/s, offset 0, destination 2112 B off. CPU 2 is the 96 MB L3 CCD, CPU 8 the 32 MB one. Cells: none → `r1024`.

| CPU, load, mode | 16 KB | 512 KB | 16 MB | 64 MB | 256 MB |
|---|---|---|---|---|---|
| 2 masked `u49_64` | 9.36→9.30 | 7.82→9.44 | 7.50→9.26 | 7.48→9.42 | 4.48→9.31 |
| 8 masked `u49_64` | 9.64→9.65 | 8.13→9.73 | 7.76→9.58 | 5.01→9.61 | 3.75→9.40 |
| 2 plain `u49_64` | 10.68→10.82 | 9.98→10.75 | 10.70→10.78 | 10.70→10.78 | 10.18→10.38 |
| 8 plain `u49_64` | 11.10→11.09 | 10.06→11.12 | 11.04→11.12 | 10.48→10.83 | 10.16→10.35 |
| 2 masked `u8_23` | 2.63→2.63 | 2.46→2.59 | 2.43→2.58 | 2.42→2.59 | 2.13→2.59 |
| 2 plain `u8_23` | 3.01→3.01 | 2.71→2.96 | 2.74→2.96 | 2.70→2.96 | 2.42→2.96 |

- Distances 256–4096 B are about equal, and `sz4` matches a single prefetch.
- Write prefetch alone never helps in cache (0.94–0.99x) and gains at most 8% in DRAM.
- `const` with plain loads: 0.97–1.04x everywhere, in line with the pair and Teddy result. With masked loads it still gains up to 1.9x in DRAM.
- `u1_8`: gains of at most 7%.
- Short calls, masked: no change for lengths up to 4096 in 16 KB. In a 16 MB set, 64 B strings cost 7–13% more with prefetch; 4096 B and longer gain 13–20%. In 256 MB, 64 KB strings take 0.43–0.48x the time.
- Huge pages, masked `u49_64`, 256 MB: 7.5 → 9.4; plain: 10.5 → 10.5. The 2x DRAM gain is partly a 4 KB page effect.
- Destination at the same 4 KB offset as the source: `u49_64` in cache is 10–14% slower masked and 20–23% slower plain.

## Causes
- **Masked loads (confirmed by counters):** at 512 KB each 64 B of source costs 2.00 L1 demand fills (source and destination) and 43 cycles; with read prefetch 1.00 and 36. Plain loads without prefetch are already at 1.22 and 34.
- **Data-dependent advance (inferred):** the next load address waits for the current load, so a miss adds to the loop's dependency chain; `const` gains much less in cache.
- **Same 4 KB offset (inferred):** store/load address aliasing.

## Not isolated
- Why runtime-masked loads leave the hardware prefetcher ineffective.
- Why write prefetch costs a few percent.
- Why short steps still gain with plain loads.
