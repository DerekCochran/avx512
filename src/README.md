# Claim tests

## Requirements
- Linux on x86-64. The claims are about the Ryzen 9 9900X3D; results on other CPUs show where they do not transfer.
- `gcc-15` by default (`CC` can select another GCC), Python 3, `taskset`, `lscpu`.
- Runners build with `-march=native` and check the features required by each test. A test missing a required feature prints `SKIP` and exits 77 before building or running. The aggregate runner continues with other claims, reports skips separately, and exits 77 if any were skipped (or 1 if a test failed). StringZilla-backed tests conservatively check their backend target attributes. Results are specific to the CPU tested.
- Run on CPUs with homogeneous features: `-march=native` targets the CPU where compilation runs, while benchmarks run on the CPUs selected by `CPUS`.
- Check the runner logic with `sh src/common/test_check_cpu.sh` and `sh src/common/test_run_all.sh`.
- Branch-miss checks need `sudo sysctl -w kernel.perf_event_paranoid=2`. Without it they report `n/a`.

## Run
```bash
src/run_all.sh                 # every claim, then the comparison
CPUS="3 9" src/run_all.sh      # choose CPUs (default: "2 8" on a 9900X3D, else 0)
```
**Why two CPUs:** the 9900X3D has two core complex dies (CCDs) with different L3 caches, because only one has 3D V-Cache. A working set can fit in L3 on one and spill to DRAM on the other, so each claim is timed on both.

| Logical CPUs | L3 | Default test CPU |
|---|---|---|
| 0–5, 12–17 | 96 MB (3D V-Cache) | 2 |
| 6–11, 18–23 | 32 MB | 8 |

Numbering can differ between systems; check yours with `lscpu -e` (the last number in the cache column identifies the L3). On other CPUs, pick one CPU per distinct L3.

Run on an idle machine. This writes `results.local.txt` per claim and `src/report.local.txt`; none are committed, and `results.txt` is not touched.

## Read the report
Each row is an assertion behind a claim, shown for the committed results and yours. Times are ratios between variants, because absolute nanoseconds differ between machines. Rows are keyed by CPU number, so with different CPUs one column reads `missing`. Rerun a failing claim before drawing a conclusion.

## Verify the agent file with AI
After `src/run_all.sh`, give an AI assistant this prompt:

> Read `.github/agents/avx512.agent.md` and `docs/avx512agent_evidence.md`. For each claim ID, read its directory in `src/`: `README.md`, the benchmark, `check.py`, `results.txt`, `results.local.txt`, and `src/report.local.txt`. Report whether (1) the benchmark really tests the claim, (2) every number and cause in the agent text is supported by the results, and (3) local results disagree with committed ones. List untagged statements in the agent file as unverified. Do not edit anything.

## Required coverage
Every claim must test, and list in its `README.md` what it does not cover (a claim of kind `fact` in the [evidence file](../docs/avx512agent_evidence.md) needs only the correctness part):
- **Correctness:** buffers from `guarded()` so over-reads fault; every length past twice the vector width and each size threshold; all alignments; every match or mismatch position; several matches in one input; bytes 0x00, 0x7F, 0x80 and 0xFF.
- **Speed:** `BENCH_LENS` and mixed lengths; early, middle, late and absent hits; `BENCH_SETS`, visiting the whole set with `visit_order()`.

## Add or update a claim
1. Create `src/Cnn-name/` with exactly these files (shared code is in `common/`):

   | File | Content |
   |---|---|
   | `bench.c` | Starts `/* Cnn: ...`; prints `PASS:` or `FAIL` for the scalar check, then the timing rows |
   | `run.sh` | Copy C01's and set `REQUIRED_FEATURES` to every ISA feature used by this test |
   | `check.py` | Docstring starts `"""Assertions behind claim Cnn:`; `check(lines)` returns `(name, value, ok)` |
   | `README.md` | Layout below |
   | `results.txt` | Committed baseline, written by `run.sh` only |

   `results.local.txt` is written by runs and ignored by git. An extra source file that `run.sh` does not build is allowed only for a manual check, and must be described under Coverage.

   A test of the claim on StringZilla's real code goes in `src/Cnn-name/stringzilla/` (or `stringzilla-<isa>/`), not in a new claim directory. It has its own `README.md`, `bench.c`, `run.sh` and `results.txt`, plus `kernel.c` and `variant.patch` if it compares a patched header. It needs a StringZilla checkout (`SZ=/path`), and `run_all.sh` does not run it. Link it from the claim's README and evidence row.
2. Write `README.md` with these lines and headings, in this order. Use `###` for anything extra.

   ```markdown
   # Cnn: title
   **Claim:** ...
   **Verdict:** ...
   **Run:** `./run.sh` (writes `results.local.txt`; the committed baseline is `results.txt`).
   ## Variants
   ## Coverage        (correctness, speed, and a "Not covered:" line)
   ## Baseline
   ## Causes          (each marked confirmed or inferred)
   ## Not isolated    (write "Nothing." if empty)
   ```
3. Put every timing run under the same lock if several people or agents share the machine: `flock /tmp/avx512-bench.lock ./run.sh`.
4. Record the baseline on a 9900X3D: `OUT=results.txt ./run.sh`.
5. Fill in the claim's Verdict and Test in the [evidence file](../docs/avx512agent_evidence.md). A claim with no row yet is added there first; see "Add or test a claim".
