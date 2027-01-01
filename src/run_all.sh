#!/bin/sh
# Build, verify and time every claim, then compare with the committed results.
cd "$(dirname "$0")" || exit 1
for claim in C[0-9]*/; do
    echo "=== $claim"
    rm -f "$claim/results.local.txt"
    OUT=results.local.txt sh "$claim/run.sh" >/dev/null || echo "FAILED to run: $claim"
done
python3 analyze.py | tee report.local.txt
! grep -q '^RESULT: some' report.local.txt
