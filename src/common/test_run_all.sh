#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp ../run_all.sh ../analyze.py "$tmp"
mkdir "$tmp/C01-skip" "$tmp/C02-pass" "$tmp/C03-fail"
cat >"$tmp/C01-skip/run.sh" <<'EOF'
#!/bin/sh
exit 77
EOF
cat >"$tmp/C02-pass/run.sh" <<'EOF'
#!/bin/sh
cd "$(dirname "$0")" || exit 1
printf '== CPU 0\nPASS: test\n' >"$OUT"
EOF
cat >"$tmp/C02-pass/check.py" <<'EOF'
def check(lines):
    return []
EOF
cat >"$tmp/C03-fail/run.sh" <<'EOF'
#!/bin/sh
if [ "${FAIL_RUN:-0}" = 1 ]; then exit 1; fi
exit 77
EOF
printf 'stale results\n' >"$tmp/C01-skip/results.local.txt"
printf 'stale results\n' >"$tmp/C03-fail/results.local.txt"

status=0
FAIL_RUN=1 sh "$tmp/run_all.sh" >"$tmp/out" || status=$?
[ "$status" -eq 1 ]
grep -q '^local: skipped$' "$tmp/report.local.txt"
grep -q '^local: run failed$' "$tmp/report.local.txt"
grep -q '^RESULT: some local checks failed' "$tmp/report.local.txt"
status=0
sh "$tmp/run_all.sh" >"$tmp/out" || status=$?
[ "$status" -eq 77 ]
grep -q '^RESULT: all executed local checks passed (2 skipped)$' "$tmp/report.local.txt"
echo "PASS: aggregate runner distinguishes skips and failures"
