#!/bin/sh
# Build, verify and time against a StringZilla checkout (SZ). Other options: ../../common/run.sh.
set -e
cd "$(dirname "$0")"
SZ=${SZ:-../../../../StringZilla}
SZ=$(cd "$SZ" && pwd)
CC=${CC:-gcc-15}
CHECK_CC=$CC
REQUIRED_FEATURES="avx512f avx512vl avx512bw avx512dq avx512vbmi avx512vnni bmi bmi2 aes vaes sha"
CHECK_CPU=../../common/check_cpu.sh
CC="$CHECK_CC" sh "$CHECK_CPU" $REQUIRED_FEATURES || exit $?
tmp=$(mktemp -d)
mkdir -p "$tmp/include/stringzilla/intersect"
cp "$SZ/include/stringzilla/intersect/icelake.h" "$tmp/include/stringzilla/intersect/"
patch -s -d "$tmp" -p1 <variant.patch
flags="-O3 -march=native -falign-loops=64 -Wall -D_GNU_SOURCE -DSTRINGZILLA_HEADER_ONLY=1 -I$SZ/include -I$SZ/c"
$CC $flags -DKERNEL=sz_xmm -c kernel.c -o "$tmp/xmm.o"
$CC -I"$tmp/include" $flags -DKERNEL=sz_w64 -DWINDOW_VARIANT=1 -c kernel.c -o "$tmp/w64.o"
$CC -I"$tmp/include" $flags -DKERNEL=sz_w64u -DWINDOW_VARIANT=2 -c kernel.c -o "$tmp/w64u.o"
$CC -I"$tmp/include" $flags -DKERNEL=sz_w64z -DWINDOW_VARIANT=3 -c kernel.c -o "$tmp/w64z.o"
CC="$CC -I../../common -DSTRINGZILLA_HEADER_ONLY=1 -DSZ_REV=\"$(git -C "$SZ" describe --always --dirty)\" -I$SZ/include -I$SZ/c"
CC="$CC $tmp/xmm.o $tmp/w64.o $tmp/w64u.o $tmp/w64z.o"
(. ../../common/run.sh)
rm -rf "$tmp"
