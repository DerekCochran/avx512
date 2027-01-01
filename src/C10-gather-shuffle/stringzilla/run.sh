#!/bin/sh
# Build, verify and time against a StringZilla checkout (SZ). Other options: ../../common/run.sh.
set -e
cd "$(dirname "$0")"
SZ=${SZ:-../../../../StringZilla}
SZ=$(cd "$SZ" && pwd)
CC=${CC:-gcc-14}
tmp=$(mktemp -d)
mkdir -p "$tmp/include/stringzilla/utf8_linebreaks"
cp "$SZ/include/stringzilla/utf8_linebreaks/icelake.h" "$tmp/include/stringzilla/utf8_linebreaks/"
patch -s -d "$tmp" -p1 <variant.patch
flags="-O3 -march=znver5 -falign-loops=64 -Wall -D_GNU_SOURCE -DSTRINGZILLA_HEADER_ONLY=1 -I$SZ/include -I$SZ/c"
$CC $flags -DKERNEL=sz_gather -c kernel.c -o "$tmp/gather.o"
$CC -I"$tmp/include" $flags -DKERNEL=sz_const -c kernel.c -o "$tmp/const.o"
CC="$CC -I../../common -DSTRINGZILLA_HEADER_ONLY=1 -DSZ_REV=\"$(git -C "$SZ" describe --always --dirty)\" -I$SZ/include -I$SZ/c"
CC="$CC $tmp/gather.o $tmp/const.o"
(. ../../common/run.sh)
rm -rf "$tmp"
