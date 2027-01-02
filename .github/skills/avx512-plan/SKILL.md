---
name: avx512-plan
description: Write one AVX-512 performance-opportunity plan (docs/plan/<flow>.md) for a single code flow. Use with the avx512 agent when asked to plan, analyze or find AVX-512 performance opportunities. Requests for a whole repository are split into one subagent per flow.
argument-hint: "[function or flow to analyze]"
---
# AVX-512 performance plan

The only output is **one Markdown document about one flow**. Do not edit source code, tests or build files.

The implementation agent has **none** of your context: not the AVX-512 rules, not this skill, not this chat. Everything it needs must be in the document.

## 0. Check the rules are loaded
The rules are the document titled "Hand-Rolled AVX-512 Performance Oportunities" (the `avx512` agent). If it is not in your context, stop and ask the user to select the `avx512` agent. A subagent without them was started wrongly: it returns that as a failure and writes nothing.

## 1. Check the scope
A **flow** is one operation, from its public entry point to its result: the callers and dispatch that lead to the kernel, the loops before and after it, and **every** kernel chosen by size or alignment inside it. Several size-class kernels for one operation are one flow. Different operations (find, reverse find, hash, ...) are different flows.

- One flow: go to step 2.
- A repository, directory, "everything", or anything with more than one flow: **do not analyze it.** Say that you will not analyze more than one flow at a time, offer to run one subagent per AVX-512 flow, and warn that each one evaluates every rule, so token use grows with the number of flows. Wait for the answer, then follow [Many flows](#many-flows).

## 2. Trace the flow
Read the code, do not infer it. Record:
- The contract: arguments, result, edge cases, which bytes may be read or written.
- Who calls the entry point, with what sizes and how often. Look at real callers.
- The dispatch path and every size class, with `file:line`.
- Loops before, between and after the kernels. Check whether they can be folded into a kernel, and whether the caller can batch work.
- Every kernel, including its head, tail and scalar fallbacks.
- How to build, test and benchmark it in this repository.
- CPU (`lscpu`), compiler version and `git rev-parse --short HEAD`.

## 3. Write the document
Create `docs/plan/<flow-name>.md` in the analyzed repository using exactly these headings. Ask before overwriting an existing plan.

````markdown
# AVX-512 plan: <flow>

> Implementation agent: this document is self-contained. Read all of it, then follow "Implementation protocol" (near the end) exactly.

## Task
The user's request, repository, commit, CPU and compiler.

## Flow
### Contract
### Call path
Entry point -> dispatch -> kernels, each with file:line.
### Size classes
| Lengths | Code path | file:line |
### Current code
Verbatim excerpts of the whole hot path: pre-loops, dispatch, kernels, tails.
### Build, test and benchmark
Exact commands and the existing test files.

## Opportunities
### O1: <title>
**Where:** file:line
**Rules:** 12, 40 (row numbers under Rule evaluation)
**Change:** what to do, with intrinsics or a code sketch.
**Expected effect:** measured figures from the rules with their conditions, or "untested".
**Risks:** semantics, over-reads, alignment, register pressure, other platforms.
**Test:** test class name, concrete sample dummy data, expected results, oracle, adversarial input, how to tell the new branch ran.
**Benchmark:** call shape, sizes, what has to get faster and what must not get slower.

## Combinations
| Set | Effect | Why | Test and benchmark |
|---|---|---|---|
| O1+O2 | compatible, conflict, subsumes or unknown | ... | ... |
| ALL | ... | ... | ... |

## Rule evaluation
| # | Section | Rule | Verdict | Reason |
|---|---|---|---|---|

## Implementation protocol

## Rules that apply to this flow
````

### Evaluate every rule
Go through the rules in your context from top to bottom, section by section. Give **every** bullet, numbered item, table row and standalone rule paragraph its own numbered row, with its first few words under Rule. Do not group, summarize or elide rows ("the UTF-8 rules are not relevant" is not allowed). Then walk the rules a second time and add any row you missed.

| Verdict | Meaning | Reason must contain |
|---|---|---|
| `USE` | Changes or constrains what the implementation does | The opportunities (`O1`), or `constraint: ...` |
| `ALREADY` | The code already follows it | `file:line` |
| `NO` | Does not apply or would not pay | Why, in terms of this flow |

Where one rule points to another ("see below", a snippet), judge both. A `NO` on speed grounds needs a measured figure from the rules or a fact about this flow; if you cannot tell, make it an opportunity to be benchmarked.

### Find opportunities and combine them
- After the rule pass, look again at the flow as a whole: fold pre-loops into kernels, share loads or masks across steps, merge or re-tune size classes, batch across calls. Add what no single rule covers.
- Keep one change per opportunity, so it can be measured alone.
- Give **every pair** of opportunities its own row, plus `ALL` when there are three or more. Ask what happens when both are done: do they share a load, table or loop; does one remove the other's benefit; do registers, ports or code size run out; do the measured figures still hold in the new loop shape?
- A combination that may beat its parts, or needs both to pay off, must say how to test and benchmark it.

## 4. Make it self-contained
- **Implementation protocol:** copy all of [protocol.md](./protocol.md), word for word.
- **Rules that apply to this flow:** copy in full, word for word, every rule marked `USE` or `ALREADY`, including its figures, limits, anti-patterns and code snippets. Always include the Target Contract, the benchmarking rules and the Mandatory Pre-Output Audit. A row number or a summary is not enough.

Then check that every rule has a row, every opportunity has every field, every pair has a combination row, and every `USE` rule appears in the copied rules. Fix what is missing.

Reply with the plan's path and a short list of the opportunities.

## Many flows
Only after the user accepts.
1. Inventory, without analyzing: search for `_mm512_`, `__m512`, `__mmask`, `zmm` and `avx512` target attributes, then follow callers up to the public operations. One entry per flow, limited to the user's task.
2. Show the list (flow, entry point, files).
3. Start **one** subagent for the first flow, wait for it to finish, check its file, then start the next. Never run them in parallel and never give one two flows. **Every subagent must be the `avx512` custom agent** (avx512.agent.md), which loads the rules into its context. Never use a general-purpose, explore or other agent. If you cannot start the `avx512` agent, stop and tell the user. Prompt:
   ```
   Follow <absolute path>/avx512-plan/SKILL.md for exactly one flow: <flow>.
   Repository: <path>. Entry point(s): <names>. Files: <paths>. User's request: <verbatim>.
   Write docs/plan/<flow-name>.md. Do not start subagents or analyze other flows.
   Return the path and the opportunity titles.
   ```
4. Finish by listing the plans and any flow that failed. Do not merge them.

If you cannot start subagents, give the user the flow list and ask them to request one at a time.
