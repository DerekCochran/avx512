# C12: loading 4 short keys from a tape with one 64 B window

**Claim:** for 4 consecutive keys of at most 16 B on a contiguous tape, one 64 B load plus `vpermb` beats 4 masked XMM loads plus inserts. StringZilla's `sz_hash_strings_icelake` uses a 128 B window (two loads plus `vpermi2b`).

**Verdict:** confirmed only when every key is known to be at most 16 B, so that there is no fit check. With a fit check and XMM fallback the gain shrinks or, with mixed lengths, turns into a loss. The 128 B window did not beat XMM loads in L1. Causes are partly inferred or not isolated (below).

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
Each builds the first 16 B of 4 keys, zero-padded, in 4 ZMM lanes, followed by the same 3 AES rounds.

| Name | Loads | Fit check | Staying in bounds at the tape end |
|---|---|---|---|
| `xmm` | 4 XMM + inserts | none | masked |
| `xmmu` | 4 XMM + inserts | none | unmasked, padded copy of the last 64 B |
| `w64` | 64 B at the first key | else `xmm` | masked |
| `w64c` | 64 B at the first key | else `xmm` | unmasked, padded copy |
| `w64s` | 64 B | else `xmm` | window slid back to end at the tape end |
| `w128` | 2 x 64 B, `vpermi2b` | else `xmm` (128 B) | masked |
| `w64nb` | 64 B at the first key | none | masked |
| `w64cnb` | 64 B at the first key | none | unmasked, padded copy |

`*nb` are valid only when all keys are at most 16 B.

## Coverage
- Correctness against a scalar reference: every fixed length 0..140 and mixtures, 0..40 and 127..131 keys, all 64 start offsets, tapes starting at the start of a buffer and ending against a guard page, offsets ending against a guard page.
- Timing: CPUs 2 and 8 of a 9900X3D, gcc 14, 16 KB to 256 MB, sequential and shuffled batches.
- Not covered: StringZilla's actual routine, which takes a variable number of keys per window and hashes longer keys in several blocks; greedy variable-count windows; anything past the 16 B prefix; scattered (non-tape) keys; batches that skip long keys and so are not adjacent; other CPUs or compilers. [stringzilla/](stringzilla/README.md) tests the window behind a fit check in the real `sz_intersect_icelake`: 1.00–1.07x the time of the XMM loads even when every batch fits.

## Baseline
CPU 2 (CPU 8 is similar). 16 KB of keys (L1), shuffled, ns per 4 keys. `miss` is `w64` branch misses per 4 keys.

| Key lengths | batches over 64 B | `xmm` | `w64` | `w64c` | `w128` | `w64nb` | `w64cnb` | miss |
|---|---|---|---|---|---|---|---|---|
| 1..16 | 0% | 1.82 | 1.65 | 1.38 | 2.01 | 1.24 | 1.16 | 0.00 |
| 1..16, 1/64 are 40..64 | 4.6% | 1.79 | 1.94 | 1.74 | 1.98 | | | 0.05 |
| 1..16, 1/16 are 40..64 | 16% | 1.79 | 2.73 | 2.57 | 2.01 | | | 0.16 |
| 1..16, 1/4 are 40..64 | 55% | 1.78 | 5.02 | 4.97 | 2.47 | | | 0.48 |
| 1..32 | 48% | 1.78 | 5.08 | 5.02 | 2.01 | | | 0.50 |
| 1..64 | 99% | 1.77 | 2.20 | 2.25 | 4.56 | | | 0.01 |
| 40..64 | 100% | 1.77 | 2.15 | 2.23 | 2.17 | | | 0.00 |

- All keys at most 16 B: `w64cnb` takes 0.64x and `w64nb` 0.68x the time of `xmm`.
- Mixed lengths: the fallback branch mispredicts at about `min(p, 1-p)` for a fallback share `p`, and `w64` takes up to 2.9x as long as `xmm`. In sequential order over a small set the predictor learns the pattern and this cost vanishes, so a repeated-input benchmark hides it.
- `w128` takes about 1.1x as long as `xmm` even when it never falls back.
- Sets of 64 MB and 256 MB read in order: at 256 MB, 1..16, `xmm` 4.42, `w64` 4.35, `w64nb` 3.70, `w64c` 1.85, `w64cnb` 1.68.
- Tape ending at an unmapped page, ns per 8-key call, guard page / mid-page: `xmm` 75 / 4.7, `w64` 85 / 4.9, `w128` 204 / 5.3, `w64nb` 85 / 3.9, `w64c` 4.5 / 4.5, `w64cnb` 3.3 / 3.3.

## Causes
- Confirmed by a controlled pair: the fallback cost follows the fallback share and branch misses (the length rows above). The tape-end cost follows the mapping of the following page (guard vs mid) and goes away with unmasked loads from a copy.
- Inferred: the guard-page cost is a masked-load microcode assist. The cost of the fit check when it never fails (`w64` vs `w64nb`) is extra front-end work.

## Not isolated
- Why unmasked ZMM loads are over 2x faster than masked ones in large sequential sets. `xmmu` removes the mask from the XMM loads and is not faster, so "masked" alone does not explain it. Also why `w64s` is slower than `w64c` in L1.
