# C11 on StringZilla: compress or `pext` in the grapheme kernel

Observation U8 in [stringzilla-observations.md](../../../tmp/stringzilla-observations.md). This times StringZilla's real kernel against claim [C11](../README.md), so `run_all.sh` does not run it.

**Finding:** StringZilla is slower, slightly: comparing per byte lane and `pext`-ing each of its 18 masks takes 0.95–0.99x the time of compressing the class bytes first.

**Run:** `./run.sh` (writes `results.local.txt`; the baseline is `results.txt`, StringZilla `10b12748`). `SZ=/path/to/StringZilla` picks another checkout.

## Variants
`compress` is `sz_utf8_graphemes_icelake` from the checkout. `pext` is the same header with [variant.patch](variant.patch). The rule engine is unchanged.

## Coverage
- Correctness: the two agree on every input; both match `sz_utf8_graphemes_serial` on all inputs tried, including random and extreme bytes; lengths 0–400 at several offsets and against a guard page, 32 KB, capacities below the cluster count.
- Speed: ASCII, Cyrillic, combining marks, Devanagari, CJK, Hangul, emoji and mixed text; 64 B to 64 KB, and a 16 MB set.
- Not covered: byte-space masks (the rule engine works on codepoint-dense masks), Clang, other flags.

## Baseline
9900X3D, both CPUs, `pext` / `compress` time: ASCII 0.95–0.99, emoji 0.97–0.99, all others 0.97–0.99.

## Causes
Not determined. The model in [C11](../README.md) had compress ahead or tied at 16–19 classes only with every class shifted.

## Not isolated
- Why `pext` wins here: shifted-class share, unused masks and the surrounding kernel were not separated.
