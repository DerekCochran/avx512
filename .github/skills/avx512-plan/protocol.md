## Implementation protocol

This is strict. Do the steps in order. Do not skip, merge or reorder them. Implement nothing that is not listed under Opportunities. Log every command and result in `<this file's name>.results.md` next to this file.

**Stop and ask the user** if the code no longer matches the excerpts, the CPU or compiler cannot meet the Target Contract, a test fails on unchanged code, or a step cannot be done.

### 1. Preconditions
- Read this whole document, including the rules at the end.
- Check the CPU flags (`lscpu`) and compiler version against the Target Contract.
- Compare every cited `file:line` with the current code.
- Build and run the existing tests. Record the result.

### 2. Scalar oracle
Write, or reuse, a scalar reference that implements the Contract under Flow. Check it by hand on the small cases.

### 3. Test classes, before changing the code
Write one test class (or the project's equivalent suite) per opportunity, in the project's test framework. Each uses the sample dummy data in that opportunity's **Test** field, compares with the oracle, and also covers:
- Lengths 0, 1, 63, 64, 65, every size-class threshold minus 1, exactly and plus 1, and one large length per size class.
- Misaligned pointers (offsets 0 to 63).
- Buffers that start and end against an unreadable page (`mmap` + `PROT_NONE`).
- Bytes 0x00 and >= 128.
- Seeded random data (print the seed), and the adversarial input named in the opportunity.
- No match, match first, match last, all match (where matching applies).
- Split updates against one-shot (streaming APIs).

Then prove each class is useful:
- It passes on the unchanged code.
- It fails after you deliberately break the code under test. Undo the break.
- It reaches the branch it is meant to test (breakpoint, counter or coverage), once that branch exists. A silent scalar fallback still passes differential tests.

### 4. Baseline benchmark, before changing the code
- Measure the whole flow from its entry point, in the shape real callers use.
- Sizes: short mixed lengths, then L1, L2, L3 and DRAM. Include random alignment.
- Build with `-falign-loops=64`. Pin with `taskset`, once per kind of core or CCD.
- Interleave baseline and variant, at least 5 runs each. Report median and spread.
- A difference inside the spread is a tie, not a win.

### 5. One opportunity at a time
For each opportunity, starting from the unchanged code and in the order listed:
1. Implement only that opportunity, so that it can be switched on and off by itself.
2. Run its test class, all earlier test classes and the existing tests, also with `-fsanitize=address,undefined`.
3. Read the asm for spills, table reloads and extra register copies.
4. Answer every item of the Mandatory Pre-Output Audit in the rules below.
5. Benchmark against the baseline.
6. Keep it only if it is faster. Otherwise revert it and record the numbers, and the cause only if you measured it. Ask the user before accepting a slowdown in any size class.

### 6. Combinations
- Work through every row of the Combinations section. Build each set that is not marked `conflict`, including rows with a rejected opportunity if the row says another change may make it pay.
- Add the winners cumulatively, one at a time. After each addition run all tests and the benchmark.
- A combination must be faster than its best member alone. Otherwise drop the member that does not pay.
- Check for interactions: register spills, port contention, changed loop stride or size thresholds, code size and alignment.

### 7. Final check
- Run all tests and test classes, and benchmark the final code against the baseline.
- Re-check size-class thresholds, since the fastest crossover may have moved.
- Report a table: opportunity, kept or rejected, speedup per size class, evidence.
