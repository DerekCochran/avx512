# C14: byte lookup tables in registers

**Claim:** A byte table of 16, 64, 128 or 256 entries is looked up faster in registers (`vpshufb`, `vpermb`, `vpermi2b`, two `vpermi2b` + a masked move) than from memory, for calls of about 8 B and up.

**Verdict:** confirmed; causes inferred.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
Each maps `out[i] = tab[in[i]]`. The vector variants load the table once per call and use a masked tail.

| Name | Lookup |
|---|---|
| `reg` | 16: `vpshufb`; 64: `vpermb`; 128: `vpermi2b`; 256: two `vpermi2b`, masked move on index bit 7 |
| `split` | 128: two `vpermb` + masked move; 256: four `vpermb` + three masked moves |
| `gather` | four `vpgatherdd` of 16 lanes |
| `scalar` | byte loads, 8 per loop step, not vectorized |

## Coverage
- Correctness, against a scalar reference that states each form's index rule (16: bit 7 gives 0, else low 4 bits; 64 / 128: low 6 / 7 bits): every length 0–300 at 64 offsets from both ends of a guarded buffer; lengths 4031–4161 holding every byte value; inputs of 0x00, 0x7F, 0x80, 0xFF and random; the table ends 3 bytes before a guard page.
- Speed: 4 KB calls over 16 KB, 512 KB, 16 MB, 64 MB and 256 MB sets; `BENCH_LENS`; mixed 0–256 B in 16 KB and 256 MB sets. Every call visits its own input and output slot in shuffled order.
- Not covered: lookups whose index depends on the previous result, tables kept in registers across calls or evicted from cache, other live vectors (see [C11](../C11-many-masks/README.md)), 16 `u32` lanes in a shuffle-heavy loop (see [C10](../C10-gather-shuffle/README.md)), tables over 256 entries, Clang. Early or late hits do not apply.
- StringZilla's real kernels: [stringzilla/](stringzilla/README.md).

## Baseline
9900X3D, both CPUs, ns per 4 KB call, by working-set size:

| Table | Set | `reg` | `split` | `gather` | `scalar` |
|---|---|---|---|---|---|
| 16 / 64 / 128 | 16 KB | 15–18 | 16–23 | 722–754 | 659–723 |
| 256 | 16 KB | 24–25 | 35–36 | 712–732 | 596–613 |
| 16 / 64 / 128 | 512 KB | 35–48 | 35–50 | 730–757 | 667–733 |
| 256 | 512 KB | 47–56 | 58–68 | 720–734 | 624–635 |
| all | 256 MB | 248–326 | 252–325 | 836–1062 | 761–1021 |

Calls in a 16 KB set, ns, all sizes:

| Length | `reg` | `scalar` |
|---|---|---|
| 0 | 1.0–1.5 | 1.3 |
| 1 | 1.5 | 1.3–1.5 |
| 8 | 1.5 | 1.9–2.2 |
| 64 | 1.3–1.5 | 10.3–11.7 |
| mixed 0–256 | 1.9–2.7 | 21–23 |

## Causes
- **Load count (inferred):** `scalar` loads the index, the entry and stores once per byte, and `gather` loads once per lane ([C04](../C04-aos-gather/README.md)); the shuffles load nothing per lookup.
- **`split` (inferred):** 128 entries take two shuffles, a test and a masked move instead of one shuffle. Beyond L2 memory hides the difference.

## Not isolated
- Why 256 MB sets run at different rates on the two CPUs.
