# C06: `vpdpbusds` saturates silently, and is no slower than `vpdpbusd`

**Claim:** `vpdpbusds` clamps each signed 32-bit lane at `INT32_MAX`, so a byte sum built on it silently returns a low total from half the input size at which `vpdpbusd` lanes (read as `u32`) wrap. Both have the same speed. StringZilla's two-cursor `sz_bytesum_icelake` is correct at the tested sizes, because its 1 MiB switch to `vpsadbw` is below every limit; in that shape the first limit is the signed `_mm512_reduce_add_epi32`, not saturation. The shape is slower in L1 than four `vpsadbw` accumulators.

**Verdict:** confirmed. Why the two-cursor shape is slower is inferred.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants

### Semantics
`_mm512_dpbusd(s)_epi32(acc, a, b)`: `a` is **unsigned**, `b` is **signed**. Bytes against ones must be `(acc, data, ones)`: swapped, 0xFF counts as -1.

| 0xFF input, last exact length | Bytes |
|---|---|
| any dot product, total via `_mm512_reduce_add_epi32` | 8,421,504 |
| two-cursor shape (half the input in that signed total) | 16,843,008 (next tested: +256) |
| `vpdpbusds`, 1 accumulator, lanes widened to `u64` | 134,744,064 |
| `vpdpbusd`, 1 accumulator, lanes zero-extended | 269,488,128 |
| `vpdpbusds`, 4 accumulators | 538,976,256 |
| `vpdpbusd`, 4 accumulators | 1,077,952,512 |

### Kernels
| Name | Kernel |
|---|---|
| `sad4` | `vpsadbw`, 4 accumulators |
| `dp1`, `dps1`, `dp4`, `dps4` | `vpdpbusd` / `vpdpbusds`, 1 or 4 accumulators |
| `two_sad`, `two_dp`, `two_dps` | `vpsadbw` forward + `vpsadbw` / `vpdpbusd` / `vpdpbusds` backward, aligned 64 B loads, masked head and tail |
| `dp1_r32` | `dp1` folded with `_mm512_reduce_add_epi32` (limits only) |

## Coverage
- Correctness, against a byte loop: every length 0–1200 at 64 offsets from both a start and an end guard page; lengths within 65 bytes of 4 KB, 64 KB and 1 MB; fills 0x00, 0x7F, 0x80, 0xFF and random.
- Limits: 0xFF, each boundary and the next length, up to 1.08 GB.
- `lane` rows: signedness, wrap and saturation in both directions.
- `ports` rows: register-only `vpdpbusd` / `vpdpbusds`, 1 and 8 chains.
- `peak` and `sum` rows as in C03.
- `sz_check.c` (manual, needs StringZilla; run once at `71e4ca7a`, passed): the real `sz_bytesum_icelake` on the same small lengths and fills, around 1 MiB at all offsets, and 0xFF up to 4.1 GiB at offset 1. It is not part of `run.sh`.
- Not covered: StringZilla's non-temporal path with other fills above 3 MiB, its dispatcher, speed of the real StringZilla kernel (see [C03 on Ice Lake](../C03-byte-sum/stringzilla-icelake/README.md)), speed offsets other than 0 and 1, other compilers or flags.

## Baseline
9900X3D, CPUs 2 and 8.
- `vpdpbusd` and `vpdpbusds`: 0.25 instructions/cycle in one chain, 1.8–1.9 in eight.
- 16 KB peak, GB/s, offset 0: `sad4` 408–499, `dp4`/`dps4` 377–386, `two_sad` 369–395, `two_dp`/`two_dps` 238–244, `dp1`/`dps1` 103–112.
- `two_dps`/`sad4`: 0.45–0.58x the rate at 16 KB offset 0, 0.73x at offset 1; 1.3–1.6x the time for shuffled 4 KB calls in L1. Close in the larger-set rows.

## Causes
- **Silent wrong totals (confirmed):** the lane rows and limits above.
- **Two-cursor shape (inferred):** half its data goes through one dot-product accumulator with latency 4; `two_sad` is much closer to `sad4`.

## Not isolated
- `dps1` is about 0.91x `dp1` on CPU 8 at 16 KB, but equal on CPU 2 and with 4 accumulators.
