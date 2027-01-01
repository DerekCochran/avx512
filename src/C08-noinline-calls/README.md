# C08: non-inlined per-block helpers in a ZMM loop

**Claim:** SysV has no callee-saved ZMM or `k` registers, but that does not mean every call spills. GCC (`-O2` and up, `-fipa-ra`) keeps ZMM values live across a direct call to a `static` helper that does not touch their registers. Across a function pointer, or a callee whose register use GCC does not know, live values go to the stack. Reloading read-only constants is then cheap; loop-carried vector state (store + reload every block) is not, when the rest of the block is short.

**Verdict:** confirmed for spills (asm, store counts) and timing; the latency explanation is inferred.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
Each 64-byte block goes through one helper (ASCII fold, then `W` add/xor pairs, 3 constants of its own plus the fold's). The caller ORs `K` probe compares, counts the hits, and updates `S` chained byte accumulators (loop-carried). All 36 combinations of `K` = 1, 4, 8, 16; `S` = 0, 4, 8; `W` = 1, 8, 32.

| Variant | Helper |
|---|---|
| `inl` | inlined |
| `call` | direct call to `static noinline` (GCC may use IPA register allocation) |
| `abi` | direct call to `noipa`: the caller assumes the plain ABI, as for another translation unit without LTO |
| `ptr` | call through a `volatile` function pointer |

## Coverage
- Correctness, against a byte loop: all 36 configurations and 4 variants; random data: every length 0–260 at 64 offsets from both a start and an end guard page; fills 0x00, 0x7F, 0x80, 0xFF: the same lengths at 3 offsets; lengths within 65 bytes of 4 KB (every 5th).
- `peak` rows: all configurations, offsets 0 and 1.
- `sum` rows (ns/call), for (4,0,1) and (8,4,8): `BENCH_LENS` and mixed 0–256, offsets 0 and 1, `BENCH_SETS` in shuffled order. With one-block calls `abi` also pays once per call to set up its frame and spill (3.3 vs 2.6 ns at 64 B, (4,0,1), L1).
- Not covered: early exit (every kernel counts the whole input), `k` registers live across calls, two helpers per block, helpers large enough to clobber most registers (then `call` must spill too), vector arguments by pointer, LTO, shared libraries (`-fPIC` exported symbols), Clang and MSVC (Clang does not enable IPA register allocation by default; not tested, expect `abi` behaviour), offsets other than 0 and 1 for speed.

## Baseline
9900X3D, 16 KB in L1, core cycles per block (both CPUs within 10%):

| K, S, W | `inl` | `call` | `abi` | `ptr` |
|---|---|---|---|---|
| 4, 0, 1 | 6.4 | 8.6 | 8.6 | 8.6 |
| 4, 0, 8 | 11.5 | 13.9 | 14.1 | 14.1 |
| 4, 0, 32 | 48 | 51 | 52 | 52 |
| 16, 0, 1 | 19.9 | 21.7 | 23.4 | 23.6 |
| 1, 4, 1 | 4.2 | 6.3 | 13.2 | 13.3 |
| 4, 4, 1 | 7.3 | 9.3 | 13.7 | 13.7 |
| 4, 4, 8 | 13.7 | 16.3 | 17.3 | 17.0 |
| 4, 4, 32 | 51 | 55 | 57 | 57 |
| 4, 8, 1 | 8.4 | 10.7 | 14.6–16.2 | 15.4–16.8 |

Per block, loads and stores (`count` rows):
- `call`, `K` <= 8: 2 loads, 1 store for every `S`: the input block plus the `call`/`ret` return address. No spills.
- `abi`/`ptr`: 1 + `S` stores, and `S` extra reloads plus the spilled probes. `K` = 4 reloads only two probes: 0x00 and 0xFF are rebuilt by instructions.
- `K` = 16 spills even inlined (3 loads, 1 store).

Asm (`objdump -d -M intel`, `call_4_4_1` vs `abi_4_4_1`): `call` keeps probes in `zmm8`/`zmm9` and accumulators in `zmm4`–`zmm7` across the call. `abi` stores four accumulators before the call, reloads them after, and compares against probes in stack memory.

## Causes
- **Spills (confirmed):** the stack moves are in the asm and the store count matches `S`; `ls_stlf` is about one per store.
- **State costs, constants do not (timing confirmed, cause inferred):** with `S` = 0, `abi`/`call` is 1.00–1.15. With `S` > 0 and `W` = 1 it adds 4–7 cycles, not growing from `S` = 4 to 8, which fits store-forwarding latency in the loop-carried chain rather than store throughput. Longer helpers hide it (`W` = 32: <= 1.1).
- **`call` over `inl` (inferred):** about 2 cycles: call/return, and the helper rebuilds its constants (`mov` + `vpbroadcast`) on every call instead of once per loop.

### StringZilla (observation F6, asm only, not timed)
At commit `71e4ca7a`, compiled with `gcc-14 -O3 -march=znver5`: the Georgian uncased-search loop in `sz_utf8_uncased_search_icelake` calls its `noinline` alarm and fold helpers, yet keeps the block in `zmm6` and the probes in `zmm7`–`zmm10` across them. It reloads a 16-bit mask and shift counts from the stack, no ZMM. Other scripts' loops and other compilers were not checked.

## Not isolated
- Whether the cost of loop-carried state is store-forwarding latency (inferred above).
