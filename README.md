# avx512 agent

This is a **Work In Progress**.  Use at your own risk.  This will be converted to a skill in the future.

An agent file for writing fast, correct AVX-512 intrinsics on the AMD Ryzen 9 9900X3D (Zen 5), with code that lets others test its claims.  Since AI can have issues with lots of directions for different use cases, I am limiting this to AVX 512 intrinsics.  I will eventually duplicate this for AVX2.

| Path | Contents |
|---|---|
| [.github/agents/avx512.agent.md](.github/agents/avx512.agent.md) | The agent instructions |
| [docs/avx512agent_evidence.md](docs/avx512agent_evidence.md) | Mapping from claim tags in the agent file to tests |
| [src/](src/README.md) | Benchmarks, committed results and how to verify them |

## Verify on your machine
```bash
src/run_all.sh
```
See [src/README.md](src/README.md) for requirements, how to compare with the committed results, and a prompt for AI verification. Only tagged statements have tests so far.


## Other repos to mine

https://github.com/intel/cryptography-primitives  
https://github.com/intel/FastPII  
https://github.com/intel/cm-compiler  