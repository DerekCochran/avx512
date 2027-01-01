# C01: line-bounded masked head in buffer compares

**Claim:** a first compare of `min(len, 64-(a&63), 64-(b&63))` bytes, meant to avoid line splits, loses to a plain unaligned loop on short, early-mismatch and mixed-length compares. It wins in some mid-mismatch and long-buffer cases.

**Verdict:** confirmed for the loss on short fixed-length compares (timing and cause). The causes of the mixed-length loss and of the wins are not isolated.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
`plain` and `linehead` run over the same pairs in the same order. Each pass visits the whole working set in shuffled order. To isolate the cause, identical code runs at three alignments: `aligned` (head covers up to 64 B), `fixed56` (both pointers at offset 56, head always 8 B) and `random`.

## Coverage
- Correctness, against a byte loop, with every buffer between inaccessible pages: every length 0–200 at all 64×64 alignments; every mismatch position for lengths 0–520; positions around each 64-byte step for lengths near 1 KB, 4 KB and 64 KB; a second, opposite mismatch after the first.
- Speed: lengths 0 to 1 MB around vector boundaries plus mixed 0–256; mismatch in the first 16 bytes, middle, last 16 bytes or none; three alignments; working sets of 16 KB, 512 KB, 16 MB, 64 MB and 256 MB.
- Not covered: unequal lengths, other compilers or flags, and use inside a larger loop. [stringzilla/](stringzilla/README.md) repeats the comparison on StringZilla's real kernel, including unequal lengths, and adds two wins: mismatch in the last 16 of 65 B, and late or no mismatch in misaligned 4 KB.

## Baseline
9900X3D, CPU 2, L1:

| Case | Alignment | plain ns | linehead ns | plain / linehead branch misses |
|---|---|---|---|---|
| equal 16 B | aligned | 1.49 | 1.50 | 0.000 / 0.000 |
| equal 16 B | fixed56 | 1.49 | 2.03 | 0.000 / 0.000 |
| equal 16 B | random | 1.49 | 5.93 | 0.000 / 0.471 |
| equal 64 B | random | 1.49 | 2.14 | 0.000 / 0.000 |
| mismatch in first 16 B, len 16 | aligned | 1.49 | 1.62 | 0.000 / 0.000 |
| mismatch in first 16 B, len 16 | fixed56 | 1.60 | 6.86 | 0.000 / 0.451 |
| mismatch in first 16 B, len 16 | random | 1.59 | 5.57 | 0.000 / 0.342 |
| equal, mixed 0–256 B | random | 6.19 | 7.75 | 0.675 / 0.703 |
| mismatch mid-way, 128 B | random | 6.46 | 4.84 | 0.461 / 0.223 |
| equal 4 KB | random | 28.07 | 24.21 | 0.000 / 0.000 |

## Causes
**Short fixed lengths (confirmed):** a second compare that always happens is cheap (equal 16 B, fixed56). The large cost and the branch misses appear together, only when the path varies between calls: whether a second compare is needed (equal 16 B, random), or which compare finds the mismatch (fixed56 mismatch).

## Not isolated
- The causes of the mixed-length loss and of the wins.
- At length 0, `linehead` still issues a masked load with an empty mask and gets slower as the working set grows (1.6 ns at 16 KB, 22.9 ns at 256 MB, against 1.5–1.75 for `plain`, which touches no memory).
