# C01 on StringZilla: `sz_order_skylake_` with its line-bounded head

Observation T1 in [stringzilla-observations.md](../../../tmp/stringzilla-observations.md). This times StringZilla's real kernel against claim [C01](../README.md), so `run_all.sh` does not run it.

**Finding:** mixed. The head makes StringZilla 1.2–5x slower on many short and early-mismatch compares, and faster (0.7–0.85x the time) on misaligned 4 KB compares and a few late-mismatch lengths.

**Run:** `./run.sh` (writes `results.local.txt`; the baseline is `results.txt`, StringZilla `10b12748`). `SZ=/path/to/StringZilla` picks another checkout.

## Variants
`szhead` calls `sz_order_skylake_` from the checkout's header. `plain` is the same code with the head block removed.

## Coverage
- Correctness: both against `sz_order_serial_`, every buffer between inaccessible pages; equal and unequal lengths 0–200 at all 64×64 alignments; every mismatch position for equal lengths 0–400; boundary lengths up to 64 KB.
- Speed: as C01, plus `prefix` rows (no mismatch, second string 1–8 bytes longer).
- Not covered: Clang, other flags, `-O2`, use inside a sort or another caller's loop.

## Baseline
9900X3D, both CPUs, 16 KB working set, `szhead` / `plain` time, random alignment:

| Case | Ratio |
|---|---|
| mismatch in first 16 B, len 16 | 2.3 |
| equal, 16 B | 2.7 |
| equal, 17 B | 3.3 |
| mismatch mid-way, 64–65 B | 3.8–4.8 |
| equal, mixed 0–256 B | 1.36 |
| equal prefix, mixed 0–256 B | 1.26–1.28 |
| mismatch mid-way, 128 B | 0.79–0.82 |
| mismatch in last 16 B, len 65 | 0.80–0.83 |
| mid, last, equal or prefix, 4 KB | 0.73–0.86 |

## Causes
- **Short losses (inferred, as C01):** branch misses rise only for `szhead` when the alignment varies between calls.
- **128 B and 65 B wins (inferred):** `plain` leaves from a block that varies between calls and misses more branches there.
- **4 KB wins (inferred):** the head aligns one of the two pointers, so its loads stop splitting cache lines.

## Not isolated
- The length-0 cost in large working sets (up to 11x), probably the empty masked load C01 also notes.
- Whether a head used only for long inputs would keep the wins without the losses.
