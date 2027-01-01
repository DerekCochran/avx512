# AVX-512 agent evidence

Maps claim tags in [avx512.agent.md](../.github/agents/avx512.agent.md) to their tests. Untagged statements have no test in this repository yet. To run them, see [src/README.md](../src/README.md).

Verdicts: **confirmed** (timing and cause tested), **cause inferred** (timing tested, cause supported but not proven), **not isolated** (timing tested, cause unknown).

| ID | Agent section | Claim | Verdict | Test and evidence |
|---|---|---|---|---|
| C01 | Compare / Early-Exit Scans | A line-bounded masked head loses on short, early-mismatch and mixed-length compares | confirmed | [src/C01-compare-line-head](../src/C01-compare-line-head/README.md) |
