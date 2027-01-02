# avx512 agent

> ℹ️ Developed by Claude Sonnet 5.6 and other AIs; guided by Derek Cochran using the Copilot harness.

This repository contains AI agents and skills for writing fast, correct AVX-512 intrinsics.  It was developed and tested on an AMD Ryzen 9 9900X3D (Zen 5), with code that lets others test its claims.  Since AI can have issues with lots of directions for different use cases, it is limited to AVX 512 intrinsics that can be tested/verified with the CPU used.

| Path | Contents |
|---|---|
| [.github/agents/avx512.agent.md](.github/agents/avx512.agent.md) | The agent instructions |
| [.github/skills/avx512-plan/](.github/skills/avx512-plan/SKILL.md) | Skill that writes a performance plan for one code flow |
| [docs/avx512agent_evidence.md](docs/avx512agent_evidence.md) | Mapping from claim tags in the agent file to tests |
| [src/](src/README.md) | Benchmarks, committed results and how to verify them |

## Planning skill

Select the `avx512` agent, then run `/avx512-plan <function or flow>`. It writes `docs/plan/<flow>.md` in the analyzed repository: a self-contained plan that another agent can implement without these rules.

It handles one flow per document. Asked to analyze a repository, it offers to run one `avx512` subagent per flow, one at a time.

> [!WARNING]
> **This uses a lot of tokens.** To stop the AI skipping items, every plan gives a verdict and a reason for every opportunity, for every flow. The rules are also loaded again for each subagent, and all guardrails plus the opportunities that apply are copied into each plan. Analyzing a whole repository multiplies all of this by the number of flows. Check the flow list before you accept it.

## Verify on your machine

```bash
src/run_all.sh
```
See [src/README.md](src/README.md) for requirements, how to compare with the committed results, and a prompt for AI verification. Only tagged statements have tests so far.


## Other repos to mine

https://github.com/intel/cryptography-primitives  
https://github.com/intel/FastPII  
https://github.com/intel/cm-compiler  