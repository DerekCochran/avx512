# AVX-512 agent evidence

Maps the claim tags (`[Cnn]`) in [avx512.agent.md](../.github/agents/avx512.agent.md) to their tests. To run the tests, see [src/README.md](../src/README.md).

## Columns

- **ID:** the claim's tag and the prefix of its `src/Cnn-*` folder.
- **Rules:** the guardrails (`G`) and opportunities (`O`) in the agent file that carry the tag. `—` means the claim is not in the agent file yet.
- **Kind:** what a test has to show.
  - `fact`: what code computes, or when it is correct. A correctness check is enough.
  - `speed`: what is faster or what something costs, including any measured figure in the tagged rule. It needs correctness checks and timings.
- **Verdict:** **confirmed** (the claim holds; for `speed`, timing and cause tested), **cause inferred** (timing tested, cause supported but not proven), **not isolated** (timing tested, cause unknown), **untested** (no test yet).
- **Test:** the test folder and what it measured.

## Add or test a claim

One row per claim. Do not bundle claims into one row, and never renumber or reuse an ID. Last used: **C110**.

To test a claim that already has a row, start at step 4.

1. Take the next free ID and update "Last used" above.
2. Tag the statement `[Cnn]` in its rule in the agent file. If it is not in the agent file yet, use `—` under Rules.
3. Add a row at the end of the table: one sentence that a test could prove wrong, its Kind, verdict `untested` and `—` under Test.
4. When you test it, follow [Add or update a claim](../src/README.md#add-or-update-a-claim), then fill in Verdict and Test. If the result disagrees with the agent file, correct the rule in the same change.

## Claims

| ID | Rules | Kind | Claim | Verdict | Test |
|---|---|---|---|---|---|
| C01 | O9 | speed | A line-bounded masked head loses on short, early-mismatch and mixed-length compares | confirmed | [src/C01-compare-line-head](../src/C01-compare-line-head/README.md); real StringZilla kernel: [src/C01-compare-line-head/stringzilla](../src/C01-compare-line-head/stringzilla/README.md) |
| C02 | O40 | speed | Vector insert loses on new, hot and collision-free keys, wins on duplicate-heavy ones; serial leftovers beat vector retry rounds | not isolated (gather isolated in L1 only) | [src/C02-hash-insert](../src/C02-hash-insert/README.md) |
| C03 | O50 | speed | Byte sum: `vpsadbw` with 4 accumulators; alternating `vpdpbusd` gains no ports, and its `u32` lanes wrap | confirmed | [src/C03-byte-sum](../src/C03-byte-sum/README.md); head alignment, short paths and real StringZilla kernel: [src/C03-byte-sum/stringzilla](../src/C03-byte-sum/stringzilla/README.md) |
| C04 | O5 | speed | Splitting 2–4 field structs: load + permute beats `gather`, which issues one load per lane; no clear winner for one field of 16 | confirmed | [src/C04-aos-gather](../src/C04-aos-gather/README.md) |
| C05 | G4, O19 | speed | `cmpeq & valid` equals a masked compare in the tail; chaining byte compares with `mask_cmpeq` does not lose in cache (the claim that it does is refuted) | tail confirmed; chaining cause inferred | [src/C05-tail-mask](../src/C05-tail-mask/README.md) |
| C06 | G13 | speed | `vpdpbusds` saturates signed lanes silently at the speed of `vpdpbusd`; signed 32-bit reduction overflows earlier; a two-ended sad + dot-product sum loses in L1 | confirmed (two-ended cause inferred) | [src/C06-bytesum-saturate](../src/C06-bytesum-saturate/README.md); real StringZilla kernel timed: [src/C03-byte-sum/stringzilla-icelake](../src/C03-byte-sum/stringzilla-icelake/README.md) |
| C07 | O14, O15 | speed | Reverse full scans match forward ones; draining from the top of a mask is slower; restarted finds are costly, but rebuilding broadcast filters is not why (a byte-list bitmap build does cost) | confirmed (causes inferred) | [src/C07-reverse-restart](../src/C07-reverse-restart/README.md) |
| C08 | O89 | speed | Per-block `noinline` helpers: GCC static direct calls keep ZMM values live; plain-ABI and pointer calls spill, costly for loop-carried state, cheap for constants | confirmed (latency cause inferred) | [src/C08-noinline-calls](../src/C08-noinline-calls/README.md) |
| C09 | O92 | speed | Variable-advance transcoding: a masked load on every iteration makes software prefetch pay (1.2–2.5x); with unmasked full windows and 49–64 B steps it mostly does not, and that is faster | confirmed (demand fills); why masked loads defeat the hardware prefetcher not isolated | [src/C09-transcode-prefetch](../src/C09-transcode-prefetch/README.md) |
| C10 | O72, O87 | speed | 16-lane lookups in shuffle-heavy loops: permutes up to 1 KB, `gather` modestly ahead in L1/L2 at light load but does not spare shuffle capacity (refuted), scalar far beyond L3; register merges for sparse lanes | confirmed (shuffle-side and load-count causes inferred; DRAM behaviour not isolated) | [src/C10-gather-shuffle](../src/C10-gather-shuffle/README.md); real StringZilla kernel: [stringzilla](../src/C10-gather-shuffle/stringzilla/README.md) |
| C11 | O69, O85 | speed | 8–19 class masks: byte space, `pext` or compress by class and shift count; hoisting 512 B–2 KB tables helps only while they stay in registers | confirmed (causes partly inferred) | [src/C11-many-masks](../src/C11-many-masks/README.md); real StringZilla kernels: [stringzilla](../src/C11-many-masks/stringzilla/README.md) |
| C12 | O51, O52 | speed | 4 short keys from a tape: one 64 B window only if all are known ≤16 B, else 4 XMM loads; no 128 B window; unmasked load with padded tail copy | confirmed (causes partly inferred; large-set masked-load cost not isolated) | [src/C12-short-key-window](../src/C12-short-key-window/README.md); real StringZilla routine: [stringzilla](../src/C12-short-key-window/stringzilla/README.md) |
| C13 | G2 | speed | Register arithmetic and cross-lane shuffles are cheap; table loads, gathers and failed store forwarding in inner loops cost more than 1–4 ZMM instructions computing the same | untested | — |
| C14 | O1 | speed | Byte LUTs of 16 / 64 / 128 / 256 entries run from registers (`vpshufb`, `vpermb`, `vpermi2b`, 4-ZMM sequence) beat byte loads and `gather` from ~8 B calls; `vpermi2b` beats the same table split into `vpermb` pieces in L1/L2 | confirmed (causes inferred) | [src/C14-byte-lut](../src/C14-byte-lut/README.md); real StringZilla kernels: [stringzilla](../src/C14-byte-lut/stringzilla/README.md) |
| C15 | O2 | fact | `vpshufbitqmb` does a 64-entry 1-bit membership test in one instruction, using `idx & 63` | untested | — |
| C16 | O3 | fact | `vgf2p8affineqb` does any per-byte GF(2)-affine map in one instruction | untested | — |
| C17 | O4 | fact | Carry-less multiply by all ones computes prefix XOR (quote state, CRC) | untested | — |
| C18 | O6, O7 | fact | 1 value or range: one compare; 2–16 values with distinct nibbles: `vpshufb` + compare, with fillers that cannot match their slot | untested | — |
| C19 | O8 | speed | Any set: the `vpermb` bitmap beats shufti and truffle in L1; 1–3 chained `cmpeq` and the nibble rule rank as listed; all tie in DRAM | untested | — |
| C20 | G11 | speed | Ordering is usually decided in the first bytes, so wide fetches do not pay; SIMD equality can pay on long, similar strings | untested | — |
| C21 | O10 | fact | Equality for `N <= len <= 2N`: two overlapping N-byte loads and one branch | untested | — |
| C22 | O11 | speed | After a mismatch, reload the two scalars from memory rather than extracting them from the ZMM | untested | — |
| C23 | G5 | fact | Unequal lengths: compare only the common bytes, then order by length, or the zero-fill gives a false mismatch | untested | — |
| C24 | O12 | speed | Find-all: drain each block's mask; restarting find-first per hit is far slower at every hit density | untested | — |
| C25 | O13 | speed | Writing hit positions: compress `iota` once and widen 8 at a time beats a `tzcnt` loop at 1/16 density and up; `tzcnt` ties or wins when hits are rare or predictable | untested | — |
| C26 | O16 | speed | Forced find-first with dense hits: checking ~8 bytes scalar before the vector loop pays in L1 | untested | — |
| C28 | O18 | speed | Four byte broadcasts beat `cmpeq_epi32` on 4 offsets + `pdep` in cache | untested | — |
| C29 | O20 | speed | Overlapping loads beat shifting or carrying masks; carry only when `p+1` is unreadable; all tie in DRAM | untested | — |
| C30 | O21 | speed | Filter offsets chosen for distinct bytes beat blindly picked first/middle/last; in UTF-8, bytes `<= 191` filter better than lead bytes | untested | — |
| C31 | O22 | fact | Needle up to 64 B: load once with a mask, verify each candidate with one masked load and compare | untested | — |
| C32 | O23 | speed | One needle over a tape: filter the tape and advance rows only on candidates, rather than calling find per string or stepping every string | untested | — |
| C33 | O24 | speed | Teddy with one load + lane shifts beats overlapping loads, and beats chained `cmpeq` from 2 literals up | untested | — |
| C34 | O25 | speed | DFA up to 64 states through `vpermb` is only ~20% faster than a scalar table; run independent streams | untested | — |
| C35 | O26 | speed | One-stream Aho-Corasick: prime parallel chains with `L-1` bytes; gather only for tables missing L2; classify-ahead gains nothing reliable | untested | — |
| C36 | O27 | speed | Any DFA in an idle state: skip with a byte-set search only if under 1 in 8 bytes leaves it | untested | — |
| C37 | O28 | fact | 64 arbitrary bits of a 512-bit state reach a GPR with `vpermb` + `vptestmb` | untested | — |
| C38 | O29 | fact | "Did any group of adjacent mask bits all pass" is one add-and-mask expression, without a loop | untested | — |
| C39 | G12 | speed | Candidate filters collapse on adversarial input; count verifications and switch strategy | untested | — |
| C40 | O30 | fact | Top up a partial 64 B block with one merge-masked load, no copy loop | untested | — |
| C41 | G7 | fact | Finalize must zero stale bytes, and results must not depend on how input was split | untested | — |
| C42 | O31 | fact | `vaesenc` / `vpshufb` per 128-bit lane batch 4 short keys with results equal to the XMM version | untested | — |
| C43 | O32 | speed | Myers bit-parallel DP, one candidate per byte lane, is far faster than one scalar candidate at a time | untested | — |
| C44 | O33 | fact | Multi-word Myers: which carries cross words, and how `hn` enters `eq` | untested | — |
| C45 | O34 | speed | `u64x8` mask lookup: `vpermi2q` or 8 scalar loads beat `i64gather` from 2 words up | untested | — |
| C46 | O35 | speed | One-word queries are latency-bound; two interleaved groups nearly double the rate | untested | — |
| C47 | O36 | fact | Different lane end positions: run branch-free to the minimum end, retire, repeat; drop lanes early under a max distance | untested | — |
| C48 | O37 | fact | Ragged lengths: mask updates by remaining bytes and refill idle lanes with `pdep` + `vpexpandq` | untested | — |
| C49 | O38 | speed | Transposing 64 × 16 B: XMM inserts + `vpermb` + dword transpose beats merge-masked ZMM loads and scalar | untested | — |
| C50 | O39 | speed | Lookup: 8 scalar loads and `i64gather` are close; prefer loads | untested | — |
| C51 | O39 | speed | Vector probe beats scalar early-exit at 0–50% hits, mostly by removing branches; scalar wins on all hits in cache | untested | — |
| C52 | O41 | speed | Beyond L3, prefetch 2 batches ahead; a branchless scalar probe needs it | untested | — |
| C53 | O42 | speed | 8-lane prefix form with 4 interleaved chains; Shoup multiply beats `f64` FMA and scalar | untested | — |
| C54 | O43 | fact | One prefix pass serves every window width: `R(i,w) = P[i+w] - P[i]*B^w` | untested | — |
| C55 | O44 | fact | High 32 bits of 16 `u32` products come from two `mul_epu32` and a blend | untested | — |
| C56 | O45 | speed | CTR: 1 ZMM per step is near 6+ interleaved, since out-of-order execution overlaps iterations | untested | — |
| C57 | O46 | fact | Little-endian counter + `vpshufb`; fold data into the last round key | untested | — |
| C58 | O47 | speed | GHASH is reduction-bound: more blocks per reduction is faster, up to 32 | untested | — |
| C59 | O48 | speed | Tail of 2+ blocks: one aggregated reduction beats one per block | untested | — |
| C60 | O49 | speed | GCM stitched: hashing the previous step's ciphertext beats the current step's and two passes | untested | — |
| C61 | O53 | speed | 16-lane SHA-256 compression is over 2x one SHA-NI stream; batch only with enough ready lanes | untested | — |
| C62 | O54 | speed | Stable 3-way partition in one pass with in-place compress beats count pass + scratch + copy-back | untested | — |
| C63 | G14 | speed | `vpcompressq` to memory is no slower than compress + store on Zen 5 | untested | — |
| C64 | O55 | speed | Sort strings as `u64` keys (7 bytes + length) rather than comparison-sorting (pointer, length) pairs | untested | — |
| C66 | O57 | speed | Previous 1–3 bytes: carry the last vector (`vpermi2b` or `valignq` + `vpalignr`) rather than reloading | untested | — |
| C67 | O58 | fact | Validate a tape of strings as one stream, with boundaries on lead bytes and a zero block after the end | untested | — |
| C68 | O59 | speed | Counting mask hits: unrolled `popcnt` beats byte accumulators + `vpsadbw` in L1 | untested | — |
| C69 | O60 | fact | Nth code point: `popcnt` per block, then `pdep` + `tzcnt` | untested | — |
| C70 | O61 | fact | Variable-width decode by compressed `iota` + `vpermb`; `pext` turns byte masks into element masks | untested | — |
| C71 | O62 | fact | Uniform 3/4-byte runs: `vpermb` into `u32` lanes, validate by mask and pattern | untested | — |
| C72 | G9, O63 | fact | Case folding traps: derive alarms from the inverse fold table; not every fold is +1 on the second byte | untested | — |
| C73 | G8 | fact | Chunk edges: advance only past whole sequences, and mask next-byte views that wrap lane 63 | untested | — |
| C74 | O64 | speed | Many (lead, second) pairs: the inverted `vpermb` test is far faster than chained `cmpeq` | untested | — |
| C75 | O65 | speed | Per-lead delta LUT folding beats range compares for 1–3 leads | untested | — |
| C76 | O66 | speed | Mixed scripts: cascaded range probes beat `vpermb` family flags + `switch`; gate rare checks on their lead bytes | untested | — |
| C77 | O67 | speed | Caseless search: fold once and carry compare masks, rather than 3 folded loads or a single-block shift | untested | — |
| C78 | O68 | speed | 1–4 classes: `pext` of test masks beats compress first and byte space | untested | — |
| C79 | O70 | speed | Unbounded lookahead with bitmap output: step 64 B and patch the open bit, rather than restarting or scanning scalar | untested | — |
| C80 | O71 | fact | "Next non-skipped byte is X" is one `pext` / `pdep` expression | untested | — |
| C82 | O73 | speed | 8 byte classes: nibble LUT pair, `vpermi2b` and 12 `cmpeq` are close to a tie; nibble pairs mark only low × high products | untested | — |
| C83 | O74 | speed | Backslash-escaped bytes from `u64` masks with a carry; a `!bs` branch pays on sparse input | untested | — |
| C84 | O75 | speed | In-string mask by CLMUL prefix XOR is faster than a shift-XOR ladder | untested | — |
| C85 | O76 | speed | Bracket skipping by `popcnt` is faster than walking bits | untested | — |
| C86 | O77 | fact | Over 64 B: masked head to `dst` alignment, aligned stores, masked tail | untested | — |
| C87 | G6, O78 | fact | `memmove` up to 256 B: load all before storing; larger overlaps copy toward the safe direction | untested | — |
| C88 | O79 | fact | Size first with a length LUT and `vpsadbw`, allocate exactly, then emit | untested | — |
| C89 | O80 | speed | 1→2 escape: per-hit path when sparse, widen + compress when dense; crossover between 1/64 and 1/16 | untested | — |
| C90 | O80 | speed | Per-hit run copy: masked reload and compress of the held register are within ~15% | untested | — |
| C91 | O81, O82 | speed | `%XY` encode and decode by `pdep` and compress; decode is far faster than scalar | untested | — |
| C92 | O83 | fact | Kernels reading `p+1` / `p+2`: finish from a padded stack copy, keeping the hot loop unmasked | untested | — |
| C93 | O84 | speed | Beyond 256 entries: cascaded `vpermi2b` beats scalar and gather up to ~2 KB | untested | — |
| C94 | O86 | speed | Wide entries with up to 8 useful bits: narrowing the table to bytes, looking up 64 and widening on store beats scalar loads and `i32gather` in L1/L2 | untested | — |
| C95 | G10 | fact | `A.byte[0]` gives output bit 7 and `A.byte[7]` bit 0 | untested | — |
| C96 | O88 | speed | Keep loop state in registers; a store per iteration costs | untested | — |
| C97 | G15 | speed | EVEX 128/256-bit forms avoid upper-state penalties from legacy SSE | untested | — |
| C98 | G15 | speed | 4K aliasing between trailing reads and recent stores costs | untested | — |
| C99 | O90 | speed | Latency-bound loops: unroll independent accumulators; two-ended cursors only for read-only loops | untested | — |
| C100 | G16 | speed | `vmovntdqa` on write-back memory does not avoid cache pollution | untested | — |
| C101 | O91 | speed | Non-temporal stores only for buffers over the CCD's L3, 64 B aligned, whole lines, with `sfence` | untested | — |
| C102 | G17 | speed | Sequential pair and Teddy scans gain nothing from software prefetch, except one case on the 32 MB CCD | untested | — |
| C103 | G19 | fact | Tail traps: `bzhi` reads the low 8 bits of the count; `1ULL << 64` and `ctzll(0)` are undefined | untested | — |
| C104 | — | speed | Open/close dead zones with different multi-byte markers (`<!--` … `-->`) can be masked across 64-byte blocks without a per-bit loop, and beat a scalar skip; ORing independently built quote and comment masks is wrong | untested | — |
| C105 | — | speed | Find-all returning each hit's byte with its position: compressing the matched bytes with the same mask versus a scalar reload per hit | untested | — |
| C106 | — | speed | Find-all returning a token ID per hit for a small byte set: one table lookup versus a chain of compares and blends | untested | — |
| C107 | O13 | speed | Writing hit positions: 8x `vpcompressq` costs about the same at any hit density, and pays only when nearly every byte hits | untested | — |
| C108 | O67 | fact | Caseless search with a fold that looks at the previous byte needs that byte across blocks | untested | — |
| C109 | O67 | fact | Caseless search with width-changing folds needs a scalar verify | untested | — |
| C110 | G18 | speed | Code layout alone can fake a ~12% prefetch gain, even in L1, in a build without `-falign-loops=64` | untested | — |

