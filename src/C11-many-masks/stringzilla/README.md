# C11 on StringZilla

Secondary tests of claim [C11](../README.md) against StringZilla's kernels; `run_all.sh` does not run them.

| Question | Test | Result |
|---|---|---|
| Compress or `pext` in the grapheme kernel | `./run.sh` | StringZilla slower, slightly |
| Normalization tables reloaded per block, redundant `&0x3F` | `normalize/run.sh` | StringZilla slower |
| Segmentation tables reloaded, spills likely? | `spills/run.sh` | spills only in word breaks; cost not measured |

## Compress or `pext` in the grapheme kernel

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

## Normalization lead classifier

**Finding:** StringZilla is slower. Inlining its out-of-line classifier (which also lets gcc keep the 64-entry table in a register) and dropping `&0x3F` takes 0.51–0.89x the time on clean Latin-1, Cyrillic and CJK text from 1 KB, and 0.84–0.92x at 64 B.

**Run:** `normalize/run.sh` (writes `normalize/results.local.txt`; baseline `normalize/results.txt`, StringZilla `10b12748`).

| Variant | `sz_utf8_find_denormalized_{icelake,skylake}` with |
|---|---|
| `base` | the headers as shipped: classifier `noinline`, called on each non-ASCII block |
| `noand` | `&0x3F` removed (`vpermb` and the Skylake nibble/quadrant split ignore those bits) |
| `inline` | `noand`, classifier force-inlined; gcc hoists the table |
| `reload` | `inline`, table address hidden so each block loads it |

- Coverage: all variants agree on every input and match serial on valid UTF-8, 5 normal forms, lengths 0–400 at several offsets and against a guard page, 32 KB; random and extreme bytes. Speed: NFC and NFD only, inputs with no violation, 64 B to 64 KB and a 16 MB set. Not covered: Clang, flagged text (scalar verify), other callers.
- Where the gain comes from: mostly the removed call. `reload` takes 0.95–1.19x the time of `inline` on the same texts, so hoisting itself is worth about 1.1x. This fits C11's "hoist when no other vectors are live", below its tested table sizes.
- `&0x3F` alone: 0.90–1.08x. Skylake is consistently 0.90–0.96x from 4 KB; on Ice Lake the effect changes sign between identical code paths, so it is code placement noise.

Not isolated: why long ASCII inputs, which never call the classifier, also gain (up to 1.4x); presumably the call-free loop compiles better.

## Register pressure in the segmentation kernels

**Finding:** tables are loaded from `.rodata`. Only word breaks spills ZMM registers, and no speed loss is shown.

**Run:** `spills/run.sh` (static counts from the asm; baseline `spills/results.txt`).

- Graphemes: no ZMM stack loads or stores, including the inlined 16-lane cascade.
- Word breaks: 84 stack loads and 50 stores. From reading the asm, most are outside the table lookup and are other live state; the table tiles come from `.rodata`. C11 found reloading from `.rodata` costs nothing once 16 vectors are live, and hoisting does not help then.
- Runes: the cascade helper is shared with graphemes; `sz_utf8_decode_icelake` does not use it.

Not tested: the cost of the word break spills, and processing 64 byte lanes per pass instead of 16 dwords (that is [C93/C94](../../../docs/avx512agent_evidence.md), not C11).
