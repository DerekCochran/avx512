#!/bin/sh
# Build, verify and time every claim, then compare with the committed results.
cd "$(dirname "$0")" || exit 1
set --
skipped=0
for claim in C[0-9]*/; do
    echo "=== $claim"
    OUT=results.local.txt sh "$claim/run.sh" >/dev/null
    status=$?
    case $status in
        0) ;;
        77) echo "SKIPPED: $claim"; skipped=1; set -- "$@" --skip "${claim%/}" ;;
        *) echo "FAILED to run: $claim (exit $status)"; set -- "$@" --failed "${claim%/}" ;;
    esac
done
python3 analyze.py "$@" >report.local.txt
status=$?
cat report.local.txt
[ "$status" -eq 0 ] || exit "$status"
[ "$skipped" -eq 0 ] || exit 77
