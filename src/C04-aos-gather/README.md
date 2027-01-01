# C04: split AoS fields with loads and permutes, not `gather`

**Claim:** to split structs of 2–4 fields into per-field arrays, load the structs contiguously and permute in registers. `vpgatherdd` is much slower because it issues one load per lane.

**Verdict:** confirmed for 2–4 `u32` fields and RGB bytes. It does not extend to reading one field of a 16-field struct, and inputs of a few structs are fastest scalar.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
| Name | Method |
|---|---|
| `scalar` | one element at a time, auto-vectorization off |
| `perm` | `w` unaligned ZMM loads per 16 structs, then `w-1` `vpermi2d` per field (RGB: 3 loads per 64 pixels, 2 `vpermi2b` per channel); masked tail |
| `gather` | one `vpgatherdd` per field per 16 structs; RGB gathers a dword per pixel and narrows each channel, scalar tail |

| Config | Struct | Fields written |
|---|---|---|
| `all2`, `all3`, `all4` | 2, 3, 4 `u32` | all |
| `rgb` | 3 bytes | all |
| `one2`, `one4`, `one8`, `one16` | 2, 4, 8, 16 `u32` | the first |

## Coverage
- Correctness, against a byte-copy loop: every config and variant, 0–200 structs at 64 offsets from the start and from the end guard page, and counts within 17 of 1024, 4096 and 65536; fills 0x00, 0x7F, 0x80, 0xFF and random. Output arrays end at a guard page.
- `peak` rows (input GB/s): 16 KB of input split repeatedly, at offset 0 and 1.
- `split` rows (ns/call): `BENCH_LENS` (in structs) and mixed 0–256, offsets 0 and 1, `BENCH_SETS` of input in shuffled order.
- `probe` rows: cycles, retired macro-ops and load dispatches per instruction, all in L1. The last two are AMD raw events.
- Not covered: offsets other than 0 and 1 for speed, aligning the head of a long input, `vpshufb`/`unpack` or `vpcompressd` forms, fewer permutes for 4 fields, XMM/YMM for short inputs, writing AoS (scatter), reducing in registers without storing, output larger than 4 MB per field, software prefetch, multiple threads.

## Baseline
9900X3D, both CPUs, `peak` rows, input GB/s:

| Config | `scalar` | `perm` | `perm`, offset 1 | `gather` |
|---|---|---|---|---|
| `all2`, `all3`, `all4` | 24–26 | 110–160 | 56–71 | 17–18 |
| `rgb` | 6 | 131–162 | 64–68 | 10 |
| `one2` | 41 | 270–278 | 104–106 | 34–35 |
| `one4` | 82–84 | 363–372 | 182–186 | 68–70 |
| `one8` | 148–158 | 424–435 | 225–230 | 137–141 |
| `one16` | 235–251 | 445–448 | 249–254 | 273–281 |

For 2–4 fields, from 8 structs up on CPU 2 (all set sizes), `gather` takes 1.5–13x the time of `perm` (`u32`); RGB 0.9–17x.

## Causes
- **`gather` (confirmed):** one 16-lane gather issues 16 load dispatches and 66 macro-ops and takes 12.7 cycles, against 1 dispatch and 0.5 cycles for a ZMM load. It costs the same when all 16 indices are equal, so this is per-lane work, not cache misses.
- **Offset 1 (inferred):** every 64 B load splits two cache lines, and `perm` runs at 0.25–0.65 of its aligned rate. It still beats `gather` for 2–4 fields.
- **Few structs (inferred):** at 0–1 structs `perm` takes 1.1–3.8x the time of `scalar`, consistent with loading its index vectors before the first masked block.

## Not isolated
- Why `gather` is slower than `scalar` for 2–4 `u32` fields in L1 despite similar load counts.
- Which of `perm`, `gather` and `scalar` wins at stride 16 (and partly 8): it changes with length, offset and set size.
