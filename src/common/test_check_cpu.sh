#!/bin/sh
set -eu
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

cat >"$tmp/compiler" <<'EOF'
#!/bin/sh
printf '  -mavx512f                   [enabled]\n'
printf '  -mgfni                      [disabled]\n'
EOF
chmod +x "$tmp/compiler"

CC="$tmp/compiler" sh ./check_cpu.sh avx512f
status=0
CC="$tmp/compiler" sh ./check_cpu.sh avx512f gfni >"$tmp/out" 2>&1 || status=$?
[ "$status" -eq 77 ]
grep -q 'required features: gfni' "$tmp/out"
status=0
CC="$tmp/compiler" sh ./check_cpu.sh typo >"$tmp/out" 2>&1 || status=$?
[ "$status" -eq 1 ]
grep -q 'did not report CPU feature: typo' "$tmp/out"
status=0
CC="$tmp/compiler" sh ./check_cpu.sh >"$tmp/out" 2>&1 || status=$?
[ "$status" -eq 1 ]
grep -q 'no required CPU features' "$tmp/out"
echo "PASS: per-test CPU feature checks"
