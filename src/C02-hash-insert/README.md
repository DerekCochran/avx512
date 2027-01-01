# C02: vector insert into a linear-probing hash set

**Claim:** hashing 8 keys, gathering their slots, masking conflicts with `vpconflictq` and scattering the winners (leftovers probed serially) is slower than a serial early-exit insert for new, hot or collision-free keys. It is faster when many keys are duplicates, and can be at high load.

This replaces an earlier statement, "1.3–2x slower at every size", which these results refute.

**Verdict:** timings confirmed. The cause is isolated only for collision-free keys in L1, where most of the gap to the best vector form is the gather.

**Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).

## Variants
| Name | Slot loads | Stores | Conflict mask | Lanes left over |
|---|---|---|---|---|
| `scalar` | serial | serial | – | – |
| `vhash` | serial (only the hash is vector) | serial | – | – |
| `ld_st` | 8 scalar loads | loop over winners | yes | serial |
| `ga_st` | gather | loop over winners | yes | serial |
| `ld_sc` | 8 scalar loads | scatter | yes | serial |
| `ga_sc` | gather | scatter | yes | serial |
| `retry` | masked gather | masked scatter | yes | more vector rounds |
| `nocf` | gather | scatter | no | serial (`spread` only) |

## Coverage
- Correctness: the table must hold exactly the distinct keys, each reachable from its home slot, and the returned count must match. The table and keys end at inaccessible pages. Cases: all 4140 ways 8 lanes can share home slots, and all 4140 ways they can repeat keys, including wrap-around; every call length 0–200 and around 1 KB and 4 KB; edge-valued keys; load up to 3/4.
- Speed: streams `new`, `half` (each key twice on average), `present`, `hot` (8 keys) and `spread` (no two keys share a home slot); final load 1/4, 2/4, 3/4; tables of 16 KB to 256 MB; call lengths from `BENCH_LENS` and mixed 0–256 (`new` at 1/4 load).
- Not covered: key 0 (reserved as empty), keys or values wider than 64 bits, deletion, resizing, other hash functions, software prefetch, multiple threads, other compilers or flags, use inside a larger loop, call length 0 (timing only).
- Small tables are refilled many times from different key streams; tables of 16 MB and up get few passes, so treat their timings as noisier.

## Baseline
`ga_sc` time / `scalar` time, 9900X3D, calls of 4096 keys, range over table sizes and both CPUs:

| Stream | load 1/4 | load 3/4 |
|---|---|---|
| `spread` | 1.2–2.3 | 1.2–2.4 |
| `new` | 1.3–1.7 | 0.9–1.2 |
| `hot` | 1.5–1.7 | 1.6–1.8 |
| `half` | 0.5–0.85 | 0.6–1.2 |

## Causes
CPU 2, 16 KB table, `spread`, 1/4 load, ns/key: `scalar` 0.45, `vhash` 0.88, `ld_st` 1.30, `ga_st` 2.09, `ld_sc` 0.52, `ga_sc` 1.01, `nocf` 1.01.

- **Gather (confirmed by substitution):** replacing it with 8 scalar loads takes 1.01 to 0.52.
- **`vpconflictq` (no measurable cost):** `ga_sc` and `nocf` stay within 10% of each other.
- **Scatter (not the problem):** it beats the loop over winners (`ld_sc` vs `ld_st`). It is not free with an empty mask: `hot`, where nearly every key is present, is faster with the loop.
- **Duplicates (inferred):** `ga_sc` has under a quarter of `scalar`'s branch misses on `half` in L1, because hits and wins are both handled by masks.

## Not isolated
- **`new` at 1/4 load (not isolated):** `ga_sc` is slower despite fewer branch misses.
- **Beyond L1 (not isolated):** the gather-vs-loads gap shrinks, and `vhash`, which only vectorizes the hash, is about 3x slower than `scalar` on `spread` at 16 MB although the probe loops compile identically.
- **`retry` (not isolated):** it has the fewest branch misses and is slower than `ga_sc` everywhere. Likely each round's gather waits for the previous one.
