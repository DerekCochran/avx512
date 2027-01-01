# AVX-512 agent evidence

Maps claim tags in [avx512.agent.md](../.github/agents/avx512.agent.md) to their tests. Untagged statements have no test in this repository yet. To run them, see [src/README.md](../src/README.md).

Verdicts: **confirmed** (timing and cause tested), **cause inferred** (timing tested, cause supported but not proven), **not isolated** (timing tested, cause unknown).

| ID | Agent section | Claim | Verdict | Test and evidence |
|---|---|---|---|---|
| C01 | Compare / Early-Exit Scans | A line-bounded masked head loses on short, early-mismatch and mixed-length compares | confirmed | [src/C01-compare-line-head](../src/C01-compare-line-head/README.md) |
| C02 | Batched Hash-Table Probing | Vector insert loses on new, hot and collision-free keys, wins on duplicate-heavy ones; serial leftovers beat vector retry rounds | not isolated (gather isolated in L1 only) | [src/C02-hash-insert](../src/C02-hash-insert/README.md) |
| C03 | Hashing & Checksums | Byte sum: `vpsadbw` with 4 accumulators; alternating `vpdpbusd` gains no ports, and its `u32` lanes wrap | confirmed | [src/C03-byte-sum](../src/C03-byte-sum/README.md) |
| C04 | Replace Memory Lookups | Splitting 2–4 field structs: load + permute beats `gather`, which issues one load per lane; no clear winner for one field of 16 | confirmed | [src/C04-aos-gather](../src/C04-aos-gather/README.md) |
