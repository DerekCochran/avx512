# C10: does a gather help a shuffle-heavy loop body?

**Claim:** in a loop that is busy with cross-lane shuffles, `vpgatherdd` beats scalar or register alternatives for a 16-lane dword lookup because it uses the load ports and leaves the shuffle ports free.

**Verdict:** refuted as stated, with a narrower win. In L1/L2 `gather` is about 15% faster than 16 scalar loads + `setr` while shuffle work is light to moderate, but once shuffles are the bottleneck it costs *more* shuffle-side time than the scalar forms. Up to 1 KB, register permutes beat it everywhere measured; far beyond L3, scalar loads do.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`). About 35 s.

## Variants
Per 16 lanes: load 16 dwords, `S` = 0, 4, 16, 32 or 64 `vpermb`, one lookup, store 64 B. The index is `(input + per-iteration key) & mask`, so the whole table is visited.
- `par`: the `vpermb` form four chains that do not depend on the lookup; their XOR joins the result.
- `ser`: `S/2` chained `vpermb` produce the index and `S/2` consume the result.

### Lookups
| Name | Lookup |
|---|---|
| `none` | no lookup (shuffle work alone) |
| `gather` | one `vpgatherdd`; `byte` rows use scale 1 and `& 0xFF` |
| `set` | index vector to the stack, 16 scalar loads, `_mm512_setr_epi32` (gcc: `vmovd`/`vpinsrd`/unpacks) |
| `stk` | same loads, assembled by 16 stores to the stack and one ZMM reload |
| `perm16`…`perm256` | `vpermd` / `vpermi2d` cascade, table held in registers (64 B–1 KB) |
| `mgather` | masked gather (sparse lanes) |
| `cge` | `vpcompressd` indices, prefix-masked gather, `vpexpandd` |
| `loop` | scalar loads over set bits into a zeroed stack array, ZMM reload |
| `ins` | scalar loads over set bits, each merged with `_mm512_mask_set1_epi32` |

Columns: `dense` rows `none gather set stk [perm]` (`byte` rows: `gather set`), `sparse` rows `mgather cge loop set ins`. Units are core cycles per 16 lanes (best of 5, variants interleaved). `len` rows are per call for length 0. `probe` rows are retired macro-ops, load dispatches and failed store-to-load forwards per iteration (AMD events 0xC1, 0x29, 0x24).

## Coverage
- Correctness, against a scalar model of the whole loop body (including the shuffles): every variant, shape and `S`; 0–200 lanes (all 64 byte offsets at `S`=16, offsets 0 and 63 otherwise), from the start of a buffer and ending at a guard page; lengths within 17 of 1024, 4096 and 65536; input and table fills 0x00, 0x7F, 0x80, 0xFF and random. Tables and output end at guard pages.
- Speed: tables of 64 B–1 KB, 16 KB, 512 KB, 16, 64 and 256 MB (byte tables 1 KB–64 MB); both CCDs; sparse masks with 0, 1, 2, 4, 8, 12, 16 and random 0–16 lanes at random positions; `BENCH_LENS` (in lanes) and mixed 0–256 at offsets 0 and 1.
- Not covered: shuffles other than `vpermb` (`vpermi2b`, `vpcompressb`, `vpexpandb`), surrounding ALU or load-heavy work, two independent gathers per iteration, XMM/YMM gathers, `i64gather`, prefetch, huge pages, several threads or an SMT sibling. StringZilla's kernels are not run by this benchmark; [stringzilla/](stringzilla/README.md) times one gathered constant in its line-break kernel (with one bad byte in 16, broadcasting the byte takes 0.86–0.98x the time).

## Baseline
9900X3D, cycles per 16 lanes, dword tables of 16 KB (both CPUs agree):

| `S` | shape | `none` | `gather` | `set` | `stk` |
|---|---|---|---|---|---|
| 0 | par | 2.4 | 19.8–20.0 | 22.5–22.8 | 27.1 |
| 16 | par | 8.2 | 19.0 | 22.8–22.9 | 29.1 |
| 32 | par | 16.5 | 23.6 | 23.8 | 30.1 |
| 64 | par | 37.8 | 45.8 | 43.8–43.9 | 39.3 |
| 16 | ser | 12.2 | 37 | 39.4 | 66 |
| 64 | ser | 111 | 156 | 146 | 189 |

- 1 KB table, `par`, `perm256` vs `gather`: 8 vs 20 (`S`=0), 14 vs 19 (16), 41 vs 46 (64).
- Byte table 16 KB, `par`: `gather` 19.2–21.7, `set` 22.8–23.3; at `S`=64, 45 vs 47.
- Larger tables, `par`, `S`<=16, `gather` vs `set`: 512 KB 22–29 vs 28–30; 16 MB 37–38 vs 44–45 (CPU 2), 43–45 vs 44–45 (CPU 8); 64 MB 92–118 vs 78–80 (CPU 2), 186–234 vs 112–142 (CPU 8); 256 MB 166–272 vs 129–165.
- Sparse, 16 KB, `par`, `S`=0, at 0/1/4/8/16 set lanes: `ins` 5/6.5/12/19/33; `mgather` 18.5 flat up to 8 set (18.5–36 at 16); `cge` 23.5. At `S`=16: `mgather` 19.6, `cge` 43.

## Causes
- **Shuffle-bound cost (inferred):** at `S`=64 `par`, `none` runs at about 1.7 `vpermb` per cycle, and `gather` adds 8 cycles, `set` 6, `stk` 1.6. So the gather competes for whatever limits `vpermb`; ports were not counted. `set` presumably pays for its `vpinsrd`/unpack instructions.
- **`gather` ahead at light load (inferred):** it issues 18 load dispatches per iteration against 35 for `set` (`probe`), which also reads the 16 indices back.
- **`stk` in `ser`, and `loop` with any lane set (confirmed):** 2 failed store-to-load forwards per iteration against 0.1 or less for `set` and `ins`. `loop` goes from about 5 cycles (no lane set, nothing to fail) to about 25.
- **`cge` under shuffle work (inferred):** `vpcompressd`/`vpexpandd` are themselves cross-lane shuffles.

## Not isolated
- Why dense `gather` loses to scalar loads far beyond L3, and why at `S`=0 it is often slower there than with more shuffles.
- Beyond L3 with few lanes set, `cge` beat `mgather` (64 MB, CPU 8, 1 lane: 32 vs 120 cycles); `ins` was faster than both (14).
- Why `gather` and `set` differ by only a few percent in either direction for byte tables at `S`=64.
