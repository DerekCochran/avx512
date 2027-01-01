#!/bin/sh
# Count ZMM stack traffic and table loads in StringZilla's compiled kernels (no timing).
# SZ=/path/to/StringZilla picks another checkout. OUT=results.txt rewrites the baseline.
set -e
cd "$(dirname "$0")"
SZ=${SZ:-../../../../../StringZilla}
CC=${CC:-gcc-14}
OUT=${OUT:-results.local.txt}
obj=$(mktemp)
trap 'rm -f "$obj"' EXIT
$CC -O3 -march=znver5 -falign-loops=64 -D_GNU_SOURCE -DSTRINGZILLA_HEADER_ONLY=1 -I"$SZ/include" -I"$SZ/c" \
    -c kernels.c -o "$obj"
{
    date -I
    echo "compiler: $($CC --version | head -1)"
    echo "StringZilla: $(git -C "$SZ" describe --always --dirty)"
    echo "Static instruction counts per function, ZMM only."
    printf '%-30s %8s %8s %11s %11s\n' function vpermi2b rodata stack_load stack_store
    objdump -d --no-show-raw-insn -M intel "$obj" | awk '
        /^[0-9a-f]+ <.*>:$/ { f = substr($2, 2, length($2) - 3); next }
        /vperm[it]2b/ { p[f]++ }
        /zmm/ && /ZMMWORD PTR \[rip/ { r[f]++ }
        /ZMMWORD PTR \[r[sb]p[^]]*\],zmm/ { s[f]++; next }
        /ZMMWORD PTR \[r[sb]p/ { l[f]++ }
        END { for (f in p) printf "%-30s %8d %8d %11d %11d\n", f, p[f], r[f], l[f], s[f] }' | sort
} >"$OUT"
cat "$OUT"
