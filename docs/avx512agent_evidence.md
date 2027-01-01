# AVX-512 agent evidence

Maps claim tags in [avx512.agent.md](../.github/agents/avx512.agent.md) to their tests. Rows marked **untested** have no test yet. To run them, see [src/README.md](../src/README.md).

Verdicts: **confirmed** (timing and cause tested), **cause inferred** (timing tested, cause supported but not proven), **not isolated** (timing tested, cause unknown).

| ID | Agent section | Claim | Verdict | Test and evidence |
|---|---|---|---|---|
| C01 | Compare / Early-Exit Scans | A line-bounded masked head loses on short, early-mismatch and mixed-length compares | confirmed | [src/C01-compare-line-head](../src/C01-compare-line-head/README.md); real StringZilla kernel: [src/C01-compare-line-head/stringzilla](../src/C01-compare-line-head/stringzilla/README.md) |
| C02 | Batched Hash-Table Probing | Vector insert loses on new, hot and collision-free keys, wins on duplicate-heavy ones; serial leftovers beat vector retry rounds | not isolated (gather isolated in L1 only) | [src/C02-hash-insert](../src/C02-hash-insert/README.md) |
| C03 | Hashing & Checksums | Byte sum: `vpsadbw` with 4 accumulators; alternating `vpdpbusd` gains no ports, and its `u32` lanes wrap | confirmed | [src/C03-byte-sum](../src/C03-byte-sum/README.md); head alignment, short paths and real StringZilla kernel: [src/C03-byte-sum/stringzilla](../src/C03-byte-sum/stringzilla/README.md) |
| C04 | Replace Memory Lookups | Splitting 2–4 field structs: load + permute beats `gather`, which issues one load per lane; no clear winner for one field of 16 | confirmed | [src/C04-aos-gather](../src/C04-aos-gather/README.md) |
| C05 | Substring Search | `cmpeq & valid` equals a masked compare in the tail; chaining byte compares with `mask_cmpeq` does not lose in cache (the claim that it does is refuted) | tail confirmed; chaining cause inferred | [src/C05-tail-mask](../src/C05-tail-mask/README.md) |
| C06 | Hashing & Checksums | `vpdpbusds` saturates signed lanes silently at the speed of `vpdpbusd`; signed 32-bit reduction overflows earlier; a two-ended sad + dot-product sum loses in L1 | confirmed (two-ended cause inferred) | [src/C06-bytesum-saturate](../src/C06-bytesum-saturate/README.md); real StringZilla kernel timed: [src/C03-byte-sum/stringzilla-icelake](../src/C03-byte-sum/stringzilla-icelake/README.md) |
| C07 | Compare / Early-Exit Scans | Reverse full scans match forward ones; draining from the top of a mask is slower; restarted finds are costly, but rebuilding broadcast filters is not why (a byte-list bitmap build does cost) | confirmed (causes inferred) | [src/C07-reverse-restart](../src/C07-reverse-restart/README.md) |
| C08 | State, Stores, & STLF | Per-block `noinline` helpers: GCC static direct calls keep ZMM values live; plain-ABI and pointer calls spill, costly for loop-carried state, cheap for constants | confirmed (latency cause inferred) | [src/C08-noinline-calls](../src/C08-noinline-calls/README.md) |
| C09 | Cache, Prefetch | Variable-advance transcoding: a masked load on every iteration makes software prefetch pay (1.2–2.5x); with unmasked full windows and 49–64 B steps it mostly does not, and that is faster | confirmed (demand fills); why masked loads defeat the hardware prefetcher not isolated | [src/C09-transcode-prefetch](../src/C09-transcode-prefetch/README.md) |
| C10 | 256-Byte LUT; Per-Codepoint Classification | 16-lane lookups in shuffle-heavy loops: permutes up to 1 KB, `gather` modestly ahead in L1/L2 at light load but does not spare shuffle capacity (refuted), scalar far beyond L3; register merges for sparse lanes | confirmed (shuffle-side and load-count causes inferred; DRAM behaviour not isolated) | [src/C10-gather-shuffle](../src/C10-gather-shuffle/README.md); real StringZilla kernel: [stringzilla](../src/C10-gather-shuffle/stringzilla/README.md) |
| C11 | Per-Codepoint Classification; 256-Byte LUT | 8–19 class masks: byte space, `pext` or compress by class and shift count; hoisting 512 B–2 KB tables helps only while they stay in registers | confirmed (causes partly inferred) | [src/C11-many-masks](../src/C11-many-masks/README.md); real StringZilla kernels: [stringzilla](../src/C11-many-masks/stringzilla/README.md) |
| C12 | Hashing & Checksums | 4 short keys from a tape: one 64 B window only if all are known ≤16 B, else 4 XMM loads; no 128 B window; unmasked load with padded tail copy | confirmed (causes partly inferred; large-set masked-load cost not isolated) | [src/C12-short-key-window](../src/C12-short-key-window/README.md); real StringZilla routine: [stringzilla](../src/C12-short-key-window/stringzilla/README.md) |
| C13 | Goal and Target Contract | Register arithmetic and cross-lane shuffles are cheap; table loads, gathers and failed store forwarding in inner loops cost more than 1–4 ZMM instructions computing the same | untested | — |
| C14 | Replace Memory Lookups | Byte LUTs of 16 / 64 / 128 / 256 entries run from registers (`vpshufb`, `vpermb`, `vpermi2b`, 4-ZMM sequence) beat byte loads and `gather` from ~8 B calls; `vpermi2b` beats the same table split into `vpermb` pieces in L1/L2 | confirmed (causes inferred) | [src/C14-byte-lut](../src/C14-byte-lut/README.md); real StringZilla kernels: [stringzilla](../src/C14-byte-lut/stringzilla/README.md) |
| C15 | Replace Memory Lookups | `vpshufbitqmb` does a 64-entry 1-bit membership test in one instruction, using `idx & 63` | untested | — |
| C16 | Replace Memory Lookups | `vgf2p8affineqb` does any per-byte GF(2)-affine map in one instruction | untested | — |
| C17 | Replace Memory Lookups | Carry-less multiply by all ones computes prefix XOR (quote state, CRC) | untested | — |
| C18 | Byte Sets | 1 value or range: one compare; 2–16 values with distinct nibbles: `vpshufb` + compare, with fillers that cannot match their slot | untested | — |
| C19 | Byte Sets | Any set: the `vpermb` bitmap beats shufti and truffle in L1; 1–3 chained `cmpeq` and the nibble rule rank as listed; all tie in DRAM | untested | — |
| C20 | Compare / Early-Exit Scans | Ordering is usually decided in the first bytes, so wide fetches do not pay; SIMD equality can pay on long, similar strings | untested | — |
| C21 | Compare / Early-Exit Scans | Equality for `N <= len <= 2N`: two overlapping N-byte loads and one branch | untested | — |
| C22 | Compare / Early-Exit Scans | After a mismatch, reload the two scalars from memory rather than extracting them from the ZMM | untested | — |
| C23 | Compare / Early-Exit Scans | Unequal lengths: compare only the common bytes, then order by length, or the zero-fill gives a false mismatch | untested | — |
| C24 | Compare / Early-Exit Scans | Find-all: drain each block's mask; restarting find-first per hit is far slower at every hit density | untested | — |
| C25 | Compare / Early-Exit Scans | Writing hit positions: compress `iota` once and widen 8 at a time beats a `tzcnt` loop at 1/16 density and up; `tzcnt` ties or wins when hits are rare or predictable | untested | — |
| C26 | Compare / Early-Exit Scans | Forced find-first with dense hits: checking ~8 bytes scalar before the vector loop pays in L1 | untested | — |
| C27 | Substring Search | Filter on 3 needle bytes, then verify; no verify needed for `len <= 3` when the offsets cover every byte | untested | — |
| C28 | Substring Search | Four byte broadcasts beat `cmpeq_epi32` on 4 offsets + `pdep` in cache | untested | — |
| C29 | Substring Search | Overlapping loads beat shifting or carrying masks; carry only when `p+1` is unreadable; all tie in DRAM | untested | — |
| C30 | Substring Search | Choose filter offsets with distinct bytes; in UTF-8 prefer continuation and ASCII bytes over lead bytes | untested | — |
| C31 | Substring Search | Needle up to 64 B: load once with a mask, verify each candidate with one masked load and compare | untested | — |
| C32 | Substring Search | One needle over a tape: filter the tape and advance rows only on candidates, rather than calling find per string or stepping every string | untested | — |
| C33 | Multi-Literal, DFA & Bitset | Teddy with one load + lane shifts beats overlapping loads, and beats chained `cmpeq` from 2 literals up | untested | — |
| C34 | Multi-Literal, DFA & Bitset | DFA up to 64 states through `vpermb` is only ~20% faster than a scalar table; run independent streams | untested | — |
| C35 | Multi-Literal, DFA & Bitset | One-stream Aho-Corasick: prime parallel chains with `L-1` bytes; gather only for tables missing L2; classify-ahead gains nothing reliable | untested | — |
| C36 | Multi-Literal, DFA & Bitset | Any DFA in an idle state: skip with a byte-set search only if under 1 in 8 bytes leaves it | untested | — |
| C37 | Multi-Literal, DFA & Bitset | 64 arbitrary bits of a 512-bit state reach a GPR with `vpermb` + `vptestmb` | untested | — |
| C38 | Multi-Literal, DFA & Bitset | "Did any group of adjacent mask bits all pass" is one add-and-mask expression, without a loop | untested | — |
| C39 | Multi-Literal, DFA & Bitset | Candidate filters collapse on adversarial input; count verifications and switch strategy | untested | — |
| C40 | Streaming State | Top up a partial 64 B block with one merge-masked load, no copy loop | untested | — |
| C41 | Streaming State | Finalize must zero stale bytes, and results must not depend on how input was split | untested | — |
| C42 | Streaming State | `vaesenc` / `vpshufb` per 128-bit lane batch 4 short keys with results equal to the XMM version | untested | — |
| C43 | Inter-Sequence Batching | Myers bit-parallel DP, one candidate per byte lane, is far faster than one scalar candidate at a time | untested | — |
| C44 | Inter-Sequence Batching | Multi-word Myers: which carries cross words, and how `hn` enters `eq` | untested | — |
| C45 | Inter-Sequence Batching | `u64x8` mask lookup: `vpermi2q` or 8 scalar loads beat `i64gather` from 2 words up | untested | — |
| C46 | Inter-Sequence Batching | One-word queries are latency-bound; two interleaved groups nearly double the rate | untested | — |
| C47 | Inter-Sequence Batching | Different lane end positions: run branch-free to the minimum end, retire, repeat; drop lanes early under a max distance | untested | — |
| C48 | Inter-Sequence Batching | Ragged lengths: mask updates by remaining bytes and refill idle lanes with `pdep` + `vpexpandq` | untested | — |
| C49 | Inter-Sequence Batching | Transposing 64 × 16 B: XMM inserts + `vpermb` + dword transpose beats merge-masked ZMM loads and scalar | untested | — |
| C50 | Batched Hash-Table Probing | Lookup: 8 scalar loads and `i64gather` are close; prefer loads | untested | — |
| C51 | Batched Hash-Table Probing | Vector probe beats scalar early-exit at 0–50% hits, mostly by removing branches; scalar wins on all hits in cache | untested | — |
| C52 | Batched Hash-Table Probing | Beyond L3, prefetch 2 batches ahead; a branchless scalar probe needs it | untested | — |
| C53 | Rolling Hash | 8-lane prefix form with 4 interleaved chains; Shoup multiply beats `f64` FMA and scalar | untested | — |
| C54 | Rolling Hash | One prefix pass serves every window width: `R(i,w) = P[i+w] - P[i]*B^w` | untested | — |
| C55 | Rolling Hash | High 32 bits of 16 `u32` products come from two `mul_epu32` and a blend | untested | — |
| C56 | AES-CTR / GHASH | CTR: 1 ZMM per step is near 6+ interleaved, since out-of-order execution overlaps iterations | untested | — |
| C57 | AES-CTR / GHASH | Little-endian counter + `vpshufb`; fold data into the last round key | untested | — |
| C58 | AES-CTR / GHASH | GHASH is reduction-bound: more blocks per reduction is faster, up to 32 | untested | — |
| C59 | AES-CTR / GHASH | Tail of 2+ blocks: one aggregated reduction beats one per block | untested | — |
| C60 | AES-CTR / GHASH | GCM stitched: hashing the previous step's ciphertext beats the current step's and two passes | untested | — |
| C61 | Hashing & Checksums | 16-lane SHA-256 compression is over 2x one SHA-NI stream; batch only with enough ready lanes | untested | — |
| C62 | Partition / String Sort | Stable 3-way partition in one pass with in-place compress beats count pass + scratch + copy-back | untested | — |
| C63 | Partition / String Sort | `vpcompressq` to memory is no slower than compress + store on Zen 5 | untested | — |
| C64 | Partition / String Sort | Sort strings as `u64` keys (7 bytes + length) rather than comparison-sorting (pointer, length) pairs | untested | — |
| C65 | UTF-8 / Case Folding | Several short sequences: one `cmpeq` per byte value, align by shifting masks, advance `64 - (K - 1)` | untested | — |
| C66 | UTF-8 / Case Folding | Previous 1–3 bytes: carry the last vector (`vpermi2b` or `valignq` + `vpalignr`) rather than reloading | untested | — |
| C67 | UTF-8 / Case Folding | Validate a tape of strings as one stream, with boundaries on lead bytes and a zero block after the end | untested | — |
| C68 | UTF-8 / Case Folding | Counting mask hits: unrolled `popcnt` beats byte accumulators + `vpsadbw` in L1 | untested | — |
| C69 | UTF-8 / Case Folding | Nth code point: `popcnt` per block, then `pdep` + `tzcnt` | untested | — |
| C70 | UTF-8 / Case Folding | Variable-width decode by compressed `iota` + `vpermb`; `pext` turns byte masks into element masks | untested | — |
| C71 | UTF-8 / Case Folding | Uniform 3/4-byte runs: `vpermb` into `u32` lanes, validate by mask and pattern | untested | — |
| C72 | UTF-8 / Case Folding | Case folding traps: derive alarms from the inverse fold table; not every fold is +1 on the second byte | untested | — |
| C73 | UTF-8 / Case Folding | Chunk edges: advance only past whole sequences, and mask next-byte views that wrap lane 63 | untested | — |
| C74 | UTF-8 / Case Folding | Many (lead, second) pairs: the inverted `vpermb` test is far faster than chained `cmpeq` | untested | — |
| C75 | UTF-8 / Case Folding | Per-lead delta LUT folding beats range compares for 1–3 leads | untested | — |
| C76 | UTF-8 / Case Folding | Mixed scripts: cascaded range probes beat `vpermb` family flags + `switch`; gate rare checks on their lead bytes | untested | — |
| C77 | UTF-8 / Case Folding | Caseless search: fold once and carry compare masks, rather than 3 folded loads or a single-block shift | untested | — |
| C78 | Per-Codepoint Classification | 1–4 classes: `pext` of test masks beats compress first and byte space | untested | — |
| C79 | Per-Codepoint Classification | Unbounded lookahead with bitmap output: step 64 B and patch the open bit, rather than restarting or scanning scalar | untested | — |
| C80 | Per-Codepoint Classification | "Next non-skipped byte is X" is one `pext` / `pdep` expression | untested | — |
| C81 | Per-Codepoint Classification | Multi-KB property tables: skip uniform blocks by range compare | untested | — |
| C82 | Quoted / Nested Text | 8 byte classes: nibble LUT pair, `vpermi2b` and 12 `cmpeq` are close to a tie; nibble pairs mark only low × high products | untested | — |
| C83 | Quoted / Nested Text | Backslash-escaped bytes from `u64` masks with a carry; a `!bs` branch pays on sparse input | untested | — |
| C84 | Quoted / Nested Text | In-string mask by CLMUL prefix XOR is faster than a shift-XOR ladder | untested | — |
| C85 | Quoted / Nested Text | Bracket skipping by `popcnt` is faster than walking bits | untested | — |
| C86 | Copy / Move / Fill | Over 64 B: masked head to `dst` alignment, aligned stores, masked tail | untested | — |
| C87 | Copy / Move / Fill | `memmove` up to 256 B: load all before storing; larger overlaps copy toward the safe direction | untested | — |
| C88 | Expanding / Shrinking Output | Size first with a length LUT and `vpsadbw`, allocate exactly, then emit | untested | — |
| C89 | Expanding / Shrinking Output | 1→2 escape: per-hit path when sparse, widen + compress when dense; crossover between 1/64 and 1/16 | untested | — |
| C90 | Expanding / Shrinking Output | Per-hit run copy: masked reload and compress of the held register are within ~15% | untested | — |
| C91 | Expanding / Shrinking Output | `%XY` encode and decode by `pdep` and compress; decode is far faster than scalar | untested | — |
| C92 | Expanding / Shrinking Output | Kernels reading `p+1` / `p+2`: finish from a padded stack copy, keeping the hot loop unmasked | untested | — |
| C93 | 256-Byte LUT | Beyond 256 entries: cascaded `vpermi2b` beats scalar and gather up to ~2 KB | untested | — |
| C94 | 256-Byte LUT | Wide entries with up to 8 useful bits: narrow the table to bytes, look up 64, widen on store | untested | — |
| C95 | Exact GFNI Matrix Gotcha | `A.byte[0]` gives output bit 7 and `A.byte[7]` bit 0 | untested | — |
| C96 | State, Stores, & STLF | Keep loop state in registers; a store per iteration costs | untested | — |
| C97 | State, Stores, & STLF | EVEX 128/256-bit forms avoid upper-state penalties from legacy SSE | untested | — |
| C98 | State, Stores, & STLF | 4K aliasing between trailing reads and recent stores costs | untested | — |
| C99 | State, Stores, & STLF | Latency-bound loops: unroll independent accumulators; two-ended cursors only for read-only loops | untested | — |
| C100 | Cache, Prefetch | `vmovntdqa` on write-back memory does not avoid cache pollution | untested | — |
| C101 | Cache, Prefetch | Non-temporal stores only for buffers over the CCD's L3, 64 B aligned, whole lines, with `sfence` | untested | — |
| C102 | Cache, Prefetch | Sequential pair and Teddy scans gain nothing from software prefetch, except one case on the 32 MB CCD | untested | — |
| C103 | Mandatory Pre-Output Audit | Tail traps: `bzhi` reads the low 8 bits of the count; `1ULL << 64` and `ctzll(0)` are undefined | untested | — |
| C104 | Quoted / Nested Text | Open/close dead zones with different multi-byte markers (`<!--` … `-->`) can be masked across 64-byte blocks without a per-bit loop, and beat a scalar skip; ORing independently built quote and comment masks is wrong (not yet in the agent file) | untested | — |
| C105 | Compare / Early-Exit Scans | Find-all returning each hit's byte with its position: compressing the matched bytes with the same mask versus a scalar reload per hit (not yet in the agent file) | untested | — |
| C106 | Byte Sets | Find-all returning a token ID per hit for a small byte set: one table lookup versus a chain of compares and blends (not yet in the agent file) | untested | — |
