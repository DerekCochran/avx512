#!/bin/sh
# Build, verify and time against a StringZilla checkout (SZ). Other options: ../../common/run.sh.
set -e
cd "$(dirname "$0")"
SZ=${SZ:-../../../../StringZilla}
SZ=$(cd "$SZ" && pwd)
CC=${CC:-gcc-15}
CHECK_CC=$CC
REQUIRED_FEATURES="avx512f avx512vl avx512bw avx512dq avx512vbmi avx512vbmi2 bmi bmi2 popcnt"
CHECK_CPU=../../common/check_cpu.sh
CC="$CHECK_CC" sh "$CHECK_CPU" $REQUIRED_FEATURES || exit $?
tmp=$(mktemp -d)
mkdir -p "$tmp/include/stringzilla/utf8_graphemes"
cp "$SZ/include/stringzilla/utf8_graphemes/icelake.h" "$tmp/include/stringzilla/utf8_graphemes/"
patch -s -d "$tmp" -p1 <variant.patch
flags="-O3 -march=native -falign-loops=64 -Wall -D_GNU_SOURCE -DSTRINGZILLA_HEADER_ONLY=1 -I$SZ/include -I$SZ/c"
$CC $flags -DKERNEL=sz_compress -c kernel.c -o "$tmp/compress.o"
$CC -I"$tmp/include" $flags -DKERNEL=sz_pext -c kernel.c -o "$tmp/pext.o"
CC="$CC -I../../common -DSTRINGZILLA_HEADER_ONLY=1 -DSZ_REV=\"$(git -C "$SZ" describe --always --dirty)\" -I$SZ/include -I$SZ/c"
CC="$CC $tmp/compress.o $tmp/pext.o"
(. ../../common/run.sh)
rm -rf "$tmp"
