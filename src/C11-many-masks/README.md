# C11: many class masks, and lookup tables under register pressure

**Claim:** (a) With 8–19 classes, compare class bytes in byte space (carry-ripple over continuations) when at most about half the classes feed a shift. If every class does, byte space still wins up to 12, ties compress at 16, and `maskz_compress` of the class bytes first wins at 19. Between the two dense forms, `pext` of each compare mask wins up to 12 classes, compress wins at 16–19 with every class shifted.
(b) Hoisting a 512 B–2 KB `permutex2var` table out of the loop helps only while the table stays in registers. With 16 live vectors, hoisting and reloading tie; with 24–32 live and 2 KB, reloading from `.rodata` is faster. Hoisting also costs the table load on every call.

**Verdict:** confirmed for the measured orderings. Causes are partly inferred.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
(a) One `u64` boundary mask per 64 B window. Class ids are one byte per text byte; `k` in `rules` is "no break between previous class `k` and class `n/2+k` or `k+1`" (mod `n`), so `rules` classes are shifted.

| Name | Masks | Previous codepoint |
|---|---|---|
| `pext` | `pext(cmpeq(cls, c), starts)` per class | `m << 1`, then `pdep` |
| `compress` | `cmpeq` on `maskz_compress(starts, cls)` | `m << 1`, then `pdep` |
| `bytes` | `mask_cmpeq(starts, cls, c)` | `(m << 1) + ~starts` |

(b) `vpermi2b` over each 128 B pair of the table, then a `mask_blend` tree on the page byte. `live` vectors each take one add of the result per 64 B block.

| Name | Table |
|---|---|
| `hoist` | loaded into locals before the loop; gcc allocates registers and stack |
| `reload` | loaded inside the loop (an `asm` barrier stops hoisting) |

## Coverage
- Masks, against a scalar codepoint loop: 8, 12, 16, 19 classes, both rule counts; every length 0–300 at 64 offsets from start and end guard pages, lengths 4031–4161 at the end guard; 1-, 2-, 3-byte and mixed codepoints; all text bytes 0x00, 0x7F, 0x80, 0xFF, 0xC0.
- Lookups, against scalar: 512 B, 1 KB, 2 KB; 0, 8, 16, 24, 32 live; lengths 0–200 at 64 offsets, 4031–4161 at 2; indices 0x00, 0x7F, 0x80, 0xFF and random; random pages in range.
- `masks` and `lookup` rows (GB/s): one 8 KB buffer, best of 15, variants interleaved.
- `msum` (19 classes, 9 rules) and `lsum` (2 KB, 16 live) rows (ns/call): `BENCH_LENS` and mixed 0–256, `BENCH_SETS` in shuffled order, offset 0 in each slot.
- Not covered: carry between windows, real Unicode rule sets, more than 64 distinct operands in GPRs, classes as bit fields, misaligned speed runs, early or late hits (no early exit), live vectors in deeper dependency chains, tables over 2 KB, `.rodata` tables out of L1, other compilers or hand-allocated registers. In StringZilla's real grapheme kernel (18 masks), `pext` beat compress by 1–5%, and hoisting its 64-entry normalization table (by inlining the classifier) gained about 1.1x ([stringzilla/](stringzilla/README.md)).

## Baseline
9900X3D, both CPUs, GB/s over an 8 KB buffer (codepoint density made no difference):

| classes / shifted | `pext` | `compress` | `bytes` |
|---|---|---|---|
| 8 / 4 | 28–29 | 20–21 | 33–34 |
| 12 / 6 | 19 | 14–15 | 21–22 |
| 16 / 8 | 13 | 11.5–12 | 16 |
| 19 / 9 | 11.5 | 11.5–12 | 14–14.5 |
| 8 / 8 | 18.5 | 15–16 | 21.5–22 |
| 12 / 12 | 13 | 11.5 | 14.5–15 |
| 16 / 16 | 8.5 | 9.7–9.9 | 10 |
| 19 / 19 | 7.2–7.4 | 8.2–8.4 | 7.0–7.2 |

Hoisted GB/s / reloaded GB/s:

| live | 512 B | 1 KB | 2 KB |
|---|---|---|---|
| 0 | 1.20–1.38 | 1.24–1.38 | 1.17–1.19 |
| 8 | 1.03–1.22 | 1.00–1.10 | 0.99–1.00 |
| 16 | 0.94–0.97 | 0.99 | 0.99 |
| 24 | 1.00 | 0.99–1.00 | 0.87–0.88 |
| 32 | 0.99–1.00 | 0.95–0.96 | 0.86 |

Absolute rates, reload, 0 live: 50–59 / 31–35 / 20 GB/s for 512 B / 1 KB / 2 KB.

2 KB, 16 live, ns/call: 1–64 B calls cost 15–17 hoisted vs 10–12 reloaded in cache; equal from about 4 KB.

Calls of 1–63 B at 19/9 in cache: `compress` 7.4, `bytes` 8.1, `pext` 9.6 ns; `bytes` leads from 64–128 B.

## Causes
- **Hoisted tables are not resident (confirmed from asm):** with 16 live vectors, the 2 KB `hoist` loop has 36 ZMM loads from the stack against 34 table loads from `.rodata` in `reload`: the same work from another address. With 0 live, 512 B and 1 KB have no stack loads.
- **Call cost (inferred):** `hoist` loads all 32 table vectors even for one block.
- **`bytes` slowing with more shifted classes (inferred):** each adds an add-with-`~starts`; dense forms need only the shift.
- **`compress` overtaking `pext` (inferred):** `compress` pays a fixed cost once, `pext` one scalar operation per class.

## Not isolated
- Why reloading beats stack spills by 13–16% at 2 KB with 24–32 live (ZMM load counts are nearly equal).
- Why `compress` trails `pext` so far at 8 classes.
- Why short calls reorder the mask variants.
