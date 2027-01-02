#!/bin/sh
# Build and verify against a StringZilla checkout.
# Environment: SZ (default: StringZilla next to this repository), CC (default gcc-15),
#              OUT (default results.local.txt; results.txt is the committed baseline).
cd "$(dirname "$0")" || exit 1
SZ=${SZ:-../../../StringZilla}
CC=${CC:-gcc-15}
OUT=${OUT:-results.local.txt}
CC="$CC" sh ../common/check_cpu.sh avx avx2 avx512f avx512vl avx512bw bmi bmi2 lzcnt || exit $?

bin=$(mktemp)
trap 'rm -f "$bin" "$bin.out"' EXIT
status=0
(
    date -I
    echo "stringzilla: $(git -C "$SZ" describe --always --dirty)"
    echo "compiler: $($CC --version | head -1)"
    for debug in 0 1; do
        echo "== STRINGZILLA_DEBUG=$debug"
        $CC -O2 -march=native -Wall -D_GNU_SOURCE -DSTRINGZILLA_HEADER_ONLY=1 -DSTRINGZILLA_DEBUG=$debug -I"$SZ/include" -I"$SZ/c" check.c -o "$bin" &&
            "$bin" || { echo "FAILED (exit $?)"; exit 1; }
    done
) >"$bin.out" 2>&1 || status=1
cp "$bin.out" "$OUT"
cat "$OUT"
exit $status
