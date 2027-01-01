# C14 on StringZilla: byte tables in the UTF-8 segmenters and delimiter search

Secondary test of claim [C14](../README.md) against StringZilla's real kernels, so `run_all.sh` does not run it.

**Findings** (variant time / StringZilla time, from 64 B, both CPUs):

| Site | Change | Result |
|---|---|---|
| Graphemes, no ASCII path | all-ASCII window: one 128-entry `vpermi2b` | StringZilla slower: 0.51–0.54x on ASCII, 0.77–0.83x with 1 non-ASCII letter in 64 |
| Delimiters, 256-entry table on 16 `u32` lanes | 64 byte lanes at once, two `vpermi2b` | StringZilla slower: 0.73–0.86x (emoji 0.90–0.93x) |
| Shared `permute256` helper, four `vpermb` | two `vpermi2b` | StringZilla slower, slightly: delimiters 0.91–0.98x, graphemes Devanagari 0.94–0.96x, emoji in graphemes and word breaks 0.97–0.98x |
| Sentences, 2 KB cascade also for ASCII | all-ASCII small lanes: one `vpermi2b` | StringZilla slower: 0.89–0.90x on ASCII, 0.90–0.92x on CJK, 0.96–0.97x on Devanagari; 1.00–1.02x where 2-byte letters prevent it |
| Word breaks, ASCII table as two `vpermb` + blend | one `vpermi2b` | no difference: 0.99–1.01x |

**Run:** `./run.sh` (writes `results.local.txt`; the baseline is `results.txt`, StringZilla `10b12748`). `SZ=/path/to/StringZilla` picks another checkout.

## Variants
[variant.patch](variant.patch) guards each change with its own `VAR_*` macro, and `run.sh` builds one object per kernel and macro.

## Coverage
- Correctness: every variant agrees with the shipped kernel on every input; the shipped kernel matches serial on all inputs tried, including invalid bytes; lengths 0–300 at several offsets and against a guard page, 32 KB, capacities below the result count, every 2-byte codepoint, a sample of 3-byte ones, extreme and random bytes.
- Speed: valid ASCII, mostly-ASCII, Latin-like, Cyrillic, Devanagari, CJK and emoji text; 16 B to 64 KB, and a 16 MB set.
- Not covered: line breaks (also calls `permute256`), text mixing scripts in long runs, speed on invalid input, Clang, other flags, combining the changes.

## Baseline
See `results.txt`. Its `v1/base` and `v2/base` columns are the time ratios of the two variants named in the `variants` line above them.

16 B calls differ: the grapheme ASCII path takes 1.07–1.08x on ASCII, and the other ratios range over 0.72–1.09x.

## Causes
- **Fewer shuffles and loads (inferred):** each change removes table loads and `vpermb` / `vpermi2b` instructions; the gain is small where the rule engine dominates.
- **Word breaks (confirmed from asm that the code differs):** one more `vpermi2b`, two fewer `vpermb`, no measured change.

## Not isolated
- Why the grapheme ASCII path is slower on 16 B calls.
