#!/bin/sh
# Build and verify against a StringZilla checkout.
# Environment: SZ (default: StringZilla next to this repository), CC (default gcc-14),
#              OUT (default results.local.txt; results.txt is the committed baseline).
cd "$(dirname "$0")" || exit 1
SZ=${SZ:-../../../StringZilla}
CC=${CC:-gcc-14}
OUT=${OUT:-results.local.txt}

bin=$(mktemp)
trap 'rm -f "$bin" "$bin.out"' EXIT
status=0
(
    date -I
    echo "stringzilla: $(git -C "$SZ" describe --always --dirty)"
    echo "compiler: $($CC --version | head -1)"
    for debug in 0 1; do
        echo "== STRINGZILLA_DEBUG=$debug"
        $CC -O2 -march=znver5 -Wall -D_GNU_SOURCE -DSTRINGZILLA_HEADER_ONLY=1 -DSTRINGZILLA_DEBUG=$debug -I"$SZ/include" -I"$SZ/c" check.c -o "$bin" &&
            "$bin" || { echo "FAILED (exit $?)"; exit 1; }
    done
) >"$bin.out" 2>&1 || status=1
cp "$bin.out" "$OUT"
cat "$OUT"
exit $status
