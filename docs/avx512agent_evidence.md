# AVX-512 agent evidence

Maps claim tags in [avx512.agent.md](../.github/agents/avx512.agent.md) to their tests. Untagged statements have no test in this repository yet. To run them, see [src/README.md](../src/README.md).

Verdicts: **confirmed** (timing and cause tested), **cause inferred** (timing tested, cause supported but not proven), **not isolated** (timing tested, cause unknown).

| ID | Agent section | Claim | Verdict | Test and evidence |
|---|---|---|---|---|
| C01 | Compare / Early-Exit Scans | A line-bounded masked head loses on short, early-mismatch and mixed-length compares | confirmed | [src/C01-compare-line-head](../src/C01-compare-line-head/README.md) |
| C02 | Batched Hash-Table Probing | Vector insert loses on new, hot and collision-free keys, wins on duplicate-heavy ones; serial leftovers beat vector retry rounds | not isolated (gather isolated in L1 only) | [src/C02-hash-insert](../src/C02-hash-insert/README.md) |
| C03 | Hashing & Checksums | Byte sum: `vpsadbw` with 4 accumulators; alternating `vpdpbusd` gains no ports, and its `u32` lanes wrap | confirmed | [src/C03-byte-sum](../src/C03-byte-sum/README.md) |
| C04 | Replace Memory Lookups | Splitting 2–4 field structs: load + permute beats `gather`, which issues one load per lane; no clear winner for one field of 16 | confirmed | [src/C04-aos-gather](../src/C04-aos-gather/README.md) |
| C05 | Substring Search | `cmpeq & valid` equals a masked compare in the tail; chaining byte compares with `mask_cmpeq` does not lose in cache (the claim that it does is refuted) | tail confirmed; chaining cause inferred | [src/C05-tail-mask](../src/C05-tail-mask/README.md) |
| C06 | Hashing & Checksums | `vpdpbusds` saturates signed lanes silently at the speed of `vpdpbusd`; signed 32-bit reduction overflows earlier; a two-ended sad + dot-product sum loses in L1 | confirmed (two-ended cause inferred) | [src/C06-bytesum-saturate](../src/C06-bytesum-saturate/README.md) |
| C07 | Compare / Early-Exit Scans | Reverse full scans match forward ones; draining from the top of a mask is slower; restarted finds are costly, but rebuilding broadcast filters is not why (a byte-list bitmap build does cost) | confirmed (causes inferred) | [src/C07-reverse-restart](../src/C07-reverse-restart/README.md) |
| C08 | State, Stores, & STLF | Per-block `noinline` helpers: GCC static direct calls keep ZMM values live; plain-ABI and pointer calls spill, costly for loop-carried state, cheap for constants | confirmed (latency cause inferred) | [src/C08-noinline-calls](../src/C08-noinline-calls/README.md) |
| C09 | Cache, Prefetch | Variable-advance transcoding: a masked load on every iteration makes software prefetch pay (1.2–2.5x); with unmasked full windows and 49–64 B steps it mostly does not, and that is faster | confirmed (demand fills); why masked loads defeat the hardware prefetcher not isolated | [src/C09-transcode-prefetch](../src/C09-transcode-prefetch/README.md) |
| C10 | 256-Byte LUT; Per-Codepoint Classification | 16-lane lookups in shuffle-heavy loops: permutes up to 1 KB, `gather` modestly ahead in L1/L2 at light load but does not spare shuffle capacity (refuted), scalar far beyond L3; register merges for sparse lanes | confirmed (shuffle-side and load-count causes inferred; DRAM behaviour not isolated) | [src/C10-gather-shuffle](../src/C10-gather-shuffle/README.md) |
| C11 | Per-Codepoint Classification; 256-Byte LUT | 8–19 class masks: byte space, `pext` or compress by class and shift count; hoisting 512 B–2 KB tables helps only while they stay in registers | confirmed (causes partly inferred) | [src/C11-many-masks](../src/C11-many-masks/README.md) |
| C12 | Hashing & Checksums | 4 short keys from a tape: one 64 B window only if all are known ≤16 B, else 4 XMM loads; no 128 B window; unmasked load with padded tail copy | confirmed (causes partly inferred; large-set masked-load cost not isolated) | [src/C12-short-key-window](../src/C12-short-key-window/README.md) |
