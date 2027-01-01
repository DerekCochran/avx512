# StringZilla vs. the AVX-512 agent file: possible mismatches

Audited: `/home/djc/git/StringZilla` at `71e4ca7a` (6.0.0-rc.1). Rules: [avx512.agent.md](../.github/agents/avx512.agent.md).

**Static reading only: nothing was built, run or benchmarked.** Every item is a lead to verify. Impacts are predictions from the rules' figures.

- Paths are relative to `include/stringzilla/`.
- Rule: the claim ID(s) and agent-file section; `—` = no claim covers it. Check the verdict in the [evidence mapping](../docs/avx512agent_evidence.md): for an untested claim, a test may fault the rule rather than StringZilla.
- Conf: confidence that the code differs as described (H/M/L), not that fixing it helps.
- Status: `open` until worked, one item per session.

## How to work an item

- Order: B items first (possible correctness bugs), then the rest.
- Remove an item only once the **real StringZilla code** has been tested and shown to have no issue. A model kernel or a partial asm check is not enough.
- Check results against the serial version: small and large inputs, odd offsets, edge cases.

Full evidence still needed for partly tested items:

| ID | So far | Still needed |
|---|---|---|
| F6 | gcc-14 Georgian loop: no vector reload (asm) | every script's loop, GCC and Clang; time against force-inline |

## Correctness

| ID | Where | Observation | How to test | Conf | Status |
|---|---|---|---|---|---|
| B1 | `find/serial.h:785-801` `sz_rfind_with_suffix_` | Old bug 3 only partly fixed: `haystack_length = remaining - 1` skips overlapping suffixes. Should be `remaining + suffix_length - 1`; recheck the early return too. | needle `b` + 299×`a`, haystack needle + `a`: expect offset 0, predicted NULL | H | confirmed (Serial, Westmere, Haswell; not Skylake); fixed in `1975796e` on local branch `fix/rfind-overlapping-suffix`, not merged. Test: [B01](../src/B01-rfind-suffix/README.md) |
| B2 | `utf8_sentences/icelake.h:52-80` cold compact | Classifies at most 32 codepoints but expands `popcnt(cold_starts)` lanes; upper bytes undefined. Malformed input only. | 64+ bytes of `\xEF`; fuzz vs serial | H (M visible) | open |
| B3 | `utf8_wordbreaks/icelake.h:257-282, 323-329` | Same 32-lane limit; valid letters can land past lane 32. | ~35×`\xE8` then 3-byte letters; vs serial | M | open |
| B4 | `utf8_graphemes/icelake.h:485` driver | `break`s on a window with no codepoint start; may merge the rest into one cluster. Serial behaviour not checked. | 100+×`\x80` mid-text; vs serial | L | open |

## Contradicts a tested claim

| ID | Where | Rule | Observation | How to test | Conf | Status |
|---|---|---|---|---|---|---|
| T1 | `compare/skylake.h:39-54` `sz_order_skylake_` | [C01] | Masked head up to alignment, the listed anti-pattern. | vs unaligned-from-0, random alignment and mismatch position | H | confirmed slower on short / early-mismatch: removing the head gives 1.2–5x (e.g. equal 16 B 5.1 vs 1.9 ns). The head wins misaligned 4 KB (0.73–0.86x) and some 65–128 B late mismatches, so a fix should keep those. Test: [T01](../src/C01-compare-line-head/stringzilla/README.md) |
| T2 | `hash/skylake.h:88-94` `sz_bytesum_skylake` | [C03] | One `vpsadbw` accumulator below 1 MiB (two in the huge path); ~2x in L1. | 1 vs 4 accumulators, 4–32 KiB | H | confirmed slower: 1.7–2.7x the time of the same function with 4 aligned accumulators at 4–32 KiB, 1.5–1.9x at 256–512 KiB; ties from 1 MiB. Fix: 4 accumulators in the mid path, keeping its short paths and aligned head. Test: [T02](../src/C03-byte-sum/stringzilla/README.md) |
| T3 | `hash/icelake.h:109-124` `sz_bytesum_icelake` | [C03] | Alternates `vpsadbw`/`vpdpbusds`, two accumulators. | vs 4× `vpsadbw` | H | confirmed slower: 1.4–1.8x the time of 4 aligned accumulators at 128 B–4 KiB, 2.0–2.6x at 16–32 KiB, 1.45–1.9x at 256–512 KiB; ties from 1 MiB. At most 13% faster than `sz_bytesum_skylake`, slower below 1 KiB. Correct. Fix as T2. Test: [T03](../src/C03-byte-sum/stringzilla-icelake/README.md) |

## Performance: scan, string, regex

| ID | Where | Rule | Observation | How to test | Conf | Status |
|---|---|---|---|---|---|---|
| S1 | `find/skylake.h:329` `sz_find_strings_skylake` | [C32] Substring (tape) | Steps every string in a block, not only candidates. | ns/string, 4 B–1 KB, no candidates | H | open |
| S3 | `find/icelake.h:115-135, 204-210` byteset | [C18] [C19] Byte Sets | Longer nibble sequence instead of 2× `vpermb`; no 1-value/range path. | compare with `sz_strings_classify_icelake_` | H | open |
| S4 | `regex/icelake.h:67-74` `find_prefixes` | [C33] Teddy | 3 overlapping loads, not 1 load + shifts. | swap and time | H | open |
| S5 | `strings/serial.h:367` and similar | [C24] [C07] Find-all | Restarts byteset find per hit and rebuilds filters. [C07]: the restart is the cost (~5 ns/hit vs 0.4–1 drained); rebuilding broadcast filters measured free. | dense escapes | H | open |
| S6 | `strings/icelake.h:237-243` JSON escape | [C89] Expanding output | Per-hit path only; no dense path. | density 1/64–1/2 | M | open |
| S7 | `strings/icelake.h:131` split | [C25] Writing hit positions | One offset stored per bit. | compress + widen, dense delimiters | M | open |
| S8 | `utf8_tokens/icelake.h:431-500` delimiters | [C25] Writing hit positions | Scalar `tzcnt` output; no ASCII fast path. | vary hit density | H | open |
| S9 | `strings/icelake.h:105` lines split | [C65] [C66] Previous bytes | 2 extra lookahead loads instead of mask shifts. | dense non-ASCII | M | open |
| S10 | `strings/icelake.h:186, 283, 308` sizing | [C88] Expanding output | `reduce_add` per block. | accumulate in a vector | M-L | open |
| S11 | `substrings/icelake.h:61-65, 114-117` | [C35] DFA | VBMI classify-ahead (rule: no reliable gain). | inline class lookup | M-L | open |
| S12 | `regex/icelake.h:141`, `hash/icelake.h:415` | [C86] Copy/Fill | Destination not aligned. | sweep destination offsets | M | open |
| S13 | `find/skylake.h:39` byte find | [C26] Find-first | No scalar head or unroll. | dense hits | L | open |

## Performance: hash, sort, intersect, DP, cipher

| ID | Where | Rule | Observation | How to test | Conf | Status |
|---|---|---|---|---|---|---|
| H1 | `hash/skylake.h:119-127`, `hash/icelake.h:151-159` | [C100] §3 | `stream_load` on write-back memory from 1 MiB. | vs `load`, 1–256 MiB | H (L loss) | open |
| H2 | `sort/skylake.h:56-127` 3-way partition | [C62] Partition | Count pass, scratch, `memcpy` back. | vs one pass in place, L1–DRAM | H | open |
| H3 | `sort/skylake.h:172-178` quicksort | [C64] Partition | Recursion; possible O(n) depth. | adversarial pivots, small stack | L-M | open |
| H4 | `levenshtein/skylake.h:112` | [C45] Inter-Sequence | `i64gather` mask lookup; also Ice Lake queries >16 symbols. | `permutex2var` / 8 loads, 1–4 words | H | open |
| H5 | `levenshtein/skylake.h:237-240`, `icelake.h:80` | [C46] Inter-Sequence | One lane group; rule says interleave two. | 1 vs 2 groups | H (M gain) | open |
| H6 | `levenshtein/icelake.h:216-219` transpose | [C49] Inter-Sequence | 4 merge-masked ZMM loads, not XMM + inserts. | transpose alone | H | open |
| H7 | `intersect/icelake.h:206, 214-215, 316` | [C02] (insert only) [C50] [C51] [C52] Hash probing | 4-way gathers/scatters; no prefetch beyond L3. | scalar probe/insert, table sizes | M | open |
| H9 | `cipher/icelake.h:467, 498` GHASH | [C58] GHASH | 8 blocks per reduction (rule: 16 → 29, 32 → 40 vs 16 GB/s). | store 16 powers | H | open |
| H10 | `cipher/icelake.h:541-545` (called `:816`) | [C59] GHASH tail | One reduction per tail block. | 112 B messages | H | open |
| H11 | `cipher/icelake.h:707-717` GCM bytes | [C13] (general only) §2 STLF | Masked store then 16 B reload. | 1–15 B updates | M | open |
| H12 | `cipher/icelake.h:262` CTR | [C56] AES-CTR | 4 ZMM per step (rule only measured 1 and 6+). | 1 / 4 / 6 | L | open |
| H13 | `hash/skylake.h:897-915` SHA-256 update | [C40] Streaming | Byte-copy loop, then 64 B reload. | 1–63 B chunks | H | open |
| H14 | `hash/icelake.h:348-354` update | [C40] Streaming | load + `vpermb` + blend, not one `mask_loadu`. | short updates | M | open |
| H15 | `ngrams/skylake.h:54-59` | [C53] Rolling hash | `f64` FMA, not Shoup (moduli may not allow it). | Shoup multiply step | L-M | open |
| H16 | `ngrams/skylake.h:211, 224` | [C53] Rolling hash | `i32gather`; only 2 chains. | scalar fill; 4 chains | L | open |
| H17 | `subdocuments/icelake.h:67` | [C84] Quoted text | Shift-XOR ladder, not CLMUL (~10% of that step). | quote-heavy JSON | M | open |

## Performance: UTF-8 folding and normalization

| ID | Where | Rule | Observation | How to test | Conf | Status |
|---|---|---|---|---|---|---|
| F1 | `utf8_uncased_fold/icelake.h:1325-~1545` | — UTF-8 (check branches reachable) | Dead branches: E1/E2/EF never reach them, so that content goes scalar. Dead code also omits some E1 folds; do not just enable it. | branch counters, fullwidth/Georgian mix | H | open |
| F2 | `utf8_uncased/icelake.h:2399-2476` find cased | [C72] UTF-8 (SIMD fallback) | One coarse hit sends the whole remainder to serial. | `，` first in large caseless text | H | open |
| F3 | `utf8_uncased/icelake.h:73, 90-108, 188, 233` | [C77] Caseless search | All 64 starts valid but advances `65-L`. | step 64, test every offset | H | open |
| F4 | `utf8_uncased/icelake.h:92-96, 213-219` | [C77] Caseless search | 3–4 folded loads per block. | fold once, carry masks | H | open |
| F5 | `utf8_uncased_fold/icelake.h:341-344` | [C09] [C102] §3 | 4 software prefetches per iteration. | remove; L1–DRAM | H | [C09] model loop: do not just remove; with masked loads one read prefetch gains 1.2–2.5x (four no better). Use `loadu` for full windows first, then little matters for 49–64 B steps. StringZilla kernel itself not timed |
| F6 | `utf8_uncased/icelake.h:2286, 2340, ~392-470` | [C08] §2 | `noinline` per-block callbacks. gcc-14 asm (Georgian loop): probes and block stay in ZMM across them, no ZMM reload. | other scripts, Clang; time force-inline | M | asm checked [C08]: no reload on GCC; not timed |
| F7 | `utf8_norm/skylake.h:53-72, 94`, `icelake.h:46-52` | [C11] Lookup tables | Tables reloaded per block; redundant `&0x3F`. | hoist and time | H | confirmed slower: inlining the `noinline` classifier (table then hoisted) takes 0.51–0.89x the time on clean non-ASCII text from 1 KB; hoisting is ~1.1x of it, the call the rest; `&0x3F` alone is negligible ([test](../src/C11-many-masks/stringzilla/README.md)) |
| F8 | `utf8_norm/skylake.h:94-105` | [C24] Find-all | One flag rescans 64 bytes in scalar. Keep combining-class state. | sparse flags | M | open |
| F9 | `utf8_uncased/icelake.h:110-125, ~442-468` | [C39] Substring (floods) | No verify budget; O(n·m). | repeated-byte haystack, tail mismatch | M | open |
| F10 | `utf8_uncased_fold/icelake.h:~787-960` | [C75] UTF-8 (delta LUT) | 32-bit lanes and range compares; store then 1-byte reload (`:825, :903`). | per-lead delta LUT | M-L | open |
| F11 | `utf8_uncased_fold/icelake.h:80-88, ~446` | [C76] Mixed scripts | OR-reduce family dispatch, not a cascade. | real mixed text | L | open |

## Performance: UTF-8 segmentation

| ID | Where | Rule | Observation | How to test | Conf | Status |
|---|---|---|---|---|---|---|
| U1 | `utf8_sentences/icelake.h:190-250` | [C81] Property tables | Any 4-byte lead sweeps 18+550 ranges ×4. | emoji vs CJK | H | open |
| U2 | `utf8_sentences/icelake.h:120, 150-164` | [C14] LUTs | ASCII takes 32 table loads, 16 `vpermi2b`. | 128-entry ASCII path | H | confirmed slower: a one-`vpermi2b` path when the small lanes are ASCII takes 0.89–0.90x on ASCII, 0.90–0.92x on CJK ([test](../src/C14-byte-lut/stringzilla/README.md)) |
| U3 | `utf8_sentences/icelake.h:127-145` | [C76] Gate rare paths | 18-range OLetter loop on every window. | gate it | H | open |
| U4 | `utf8_runes/icelake.h:248`; `utf8_tokens/icelake.h:283-287` | [C14] 256-byte LUT | 4 `vpermb` on 16 dwords, not 2 `vpermi2b` on 64 bytes. | isolated lookup | H | confirmed slower: byte-lane lookup in delimiters takes 0.73–0.86x from 64 B (emoji 0.90–0.93x); 2 `vpermi2b` inside the shared helper 0.91–0.98x ([test](../src/C14-byte-lut/stringzilla/README.md)) |
| U5 | `utf8_runes/icelake.h:286`; `utf8_graphemes/icelake.h:89`; `utf8_wordbreaks/icelake.h:185-210` | [C11] Register pressure | 16 lanes per pass; tables reloaded, spills likely. | read asm | M-H | asm checked: graphemes has no ZMM spills; word breaks spills 50 ZMM, mostly not table data; reloading from `.rodata` is fine per [C11]. No loss shown; 16-lanes-per-pass not timed ([C93]) ([test](../src/C11-many-masks/stringzilla/README.md)) |
| U6 | `utf8_runes/icelake.h:339-346`; `utf8_wordbreaks/icelake.h:257-282`; `utf8_linebreaks/icelake.h:121, 378-380` | [C10] Property tables | Gathers, including compress→gather→expand; line breaks gathers a constant U+FFFD. [C10]: in L1/L2 with light shuffle work the gather is ~15% faster than scalar loads (keep; not a shuffle-port saving when shuffle-bound). Compress there narrows 64 byte lanes, which the tested dword `cge` does not model. Constant gather untested. | precompute constant | M | confirmed slower on malformed input: broadcasting the U+FFFD byte takes 0.86–0.98x the time with 1 bad byte in 16 ([test](../src/C10-gather-shuffle/stringzilla/README.md)); other gathers fine per [C10] |
| U7 | `utf8_graphemes/icelake.h:75-330` | [C14] ASCII path | No 128-entry fast path. | ASCII benchmark | H | confirmed slower: an all-ASCII path takes 0.51–0.54x on ASCII and 0.77–0.83x with 1 non-ASCII letter in 64, from 64 B; 1.07–1.08x on 16 B ASCII calls ([test](../src/C14-byte-lut/stringzilla/README.md)) |
| U8 | `utf8_graphemes/icelake.h:335-398` | [C11] [C78] Per-codepoint | Compress then compares, not `pext` of test masks. | both variants | L | confirmed slower, slightly: `pext` of per-lane masks takes 0.95–0.99x the time of compress ([test](../src/C11-many-masks/stringzilla/README.md)) |
| U10 | `utf8_wordbreaks/icelake.h:162, 463-475` | [C81] Property tables | 87+69 range scans when ZWJ present. | ZWJ-heavy text | M | open |
| U11 | `utf8_runes/icelake.h:520-540` count | [C68] Counting hits | Byte accumulators + `vpsadbw`, not unrolled `popcnt`. | L1 A/B | H | open |
| U12 | `utf8_tokens/icelake.h:74-75, 166-167` | [C18] Byte Sets #1 | Extra compares instead of `sub`+`cmple`; ungated multibyte. | time it | M (small) | open |
| U13 | `utf8_linebreaks/icelake.h:550-581` | [C96] (loosely) §2 | Side arrays stored, then read by scalar. | profile | L | open |

## Coverage

- Read: AVX-512 kernels for compare, find, substrings, regex, strings, hash, intersect, sort, cipher, ngrams, levenshtein, subdocuments and the `utf8_*` families.
- Not fully read: dispatch, most serial helpers (including the sentence rule engine), table contents.
- Old bugs: 1, 2, 7, 11, 13, 23 look fixed; 4 and the shared-prefix case of 12 appear fixed; 3 is B1; 8–10 code is gone; 5 and 6 not checked.
- No AVX-512 tail-mask, shift ≥64 or `bzhi` >255 defect was found.
