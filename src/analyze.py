#!/usr/bin/env python3
"""Check every claim's committed baseline (results.txt) and local run (results.local.txt)."""
import argparse
import importlib.util
import sys
from pathlib import Path


def sections(path):
    """Split a results file into (header lines, {cpu: lines})."""
    header, cpus, current = [], {}, None
    for line in path.read_text().splitlines():
        if line.startswith("== CPU "):
            current = cpus.setdefault(line[7:], [])
        else:
            (header if current is None else current).append(line)
    return header, cpus


def evaluate(claim, path):
    """Returns (header, {(cpu, check name): (value, ok)})."""
    if not path.exists():
        return [], {}
    spec = importlib.util.spec_from_file_location(claim.name.replace("-", "_"), claim / "check.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    header, cpus = sections(path)
    results = {}
    for cpu, lines in cpus.items():
        correct = any(l.startswith("PASS:") for l in lines) and not any(l.startswith("FAIL") for l in lines)
        results[cpu, "matches scalar reference"] = (None, correct)
        for name, value, ok in module.check(lines):
            results[cpu, name] = (value, ok)
    return header, results


def cell(entry):
    if entry is None:
        return "missing"
    value, ok = entry
    status = {True: "pass", False: "FAIL", None: "n/a"}[ok]
    return status if value is None else f"{status} {value:.3f}"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skip", action="append", default=[])
    parser.add_argument("--failed", action="append", default=[])
    args = parser.parse_args()
    failed = False
    for claim in sorted(Path(__file__).parent.glob("C[0-9]*")):
        base_head, base = evaluate(claim, claim / "results.txt")
        unavailable = claim.name in args.skip or claim.name in args.failed
        local_head, local = ([], {}) if unavailable else evaluate(claim, claim / "results.local.txt")
        print(f"\n## {claim.name}")
        for title, head in (("committed", base_head), ("local", local_head)):
            state = "skipped" if claim.name in args.skip else "run failed"
            print(f"{title}: {state if title == 'local' and unavailable else '; '.join(head) or 'no results'}")
        print(f"{'CPU':<4} {'check':<58} {'committed':<12} local")
        for key in dict.fromkeys([*base, *local]):
            print(f"{key[0]:<4} {key[1]:<58} {cell(base.get(key)):<12} {cell(local.get(key))}")
        if claim.name not in args.skip and (not local or any(ok is False for _, ok in local.values())):
            failed = True
    result = "some local checks failed or did not run" if failed else "all executed local checks passed"
    print("\nRESULT:", result, f"({len(args.skip)} skipped)")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    sys.exit(main())
