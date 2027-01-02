#!/bin/sh
# Build, verify and time against a StringZilla checkout (SZ). Other options: ../../common/run.sh.
set -e
cd "$(dirname "$0")"
SZ=${SZ:-../../../../StringZilla}
SZ=$(cd "$SZ" && pwd)
CC=${CC:-gcc-15}
CHECK_CC=$CC
REQUIRED_FEATURES="avx512f avx512vl avx512bw avx512dq avx512vbmi avx512vbmi2 bmi bmi2 lzcnt popcnt"
CHECK_CPU=../../common/check_cpu.sh
CC="$CHECK_CC" sh "$CHECK_CPU" $REQUIRED_FEATURES || exit $?
tmp=$(mktemp -d)
for family in runes tokens graphemes sentences wordbreaks; do
    mkdir -p "$tmp/include/stringzilla/utf8_$family"
    cp "$SZ/include/stringzilla/utf8_$family/icelake.h" "$tmp/include/stringzilla/utf8_$family/"
done
patch -s -d "$tmp" -p1 <variant.patch
flags="-O3 -march=native -falign-loops=64 -Wall -D_GNU_SOURCE -DSTRINGZILLA_HEADER_ONLY=1 -I$SZ/include -I$SZ/c"
objects=
kernel() { # name, family, variant macro
    $CC -I"$tmp/include" $flags -DKERNEL="$1" -DFAMILY_"$2" ${3:+-D$3} -c kernel.c -o "$tmp/$1.o"
    objects="$objects $tmp/$1.o"
}
kernel g_base GRAPHEMES
kernel g_ascii GRAPHEMES VAR_GRAPHEMES_ASCII
kernel g_lut GRAPHEMES VAR_LUT256
kernel s_base SENTENCES
kernel s_ascii SENTENCES VAR_SENTENCES_ASCII
kernel s_lut SENTENCES VAR_LUT256
kernel w_base WORDS
kernel w_ascii WORDS VAR_WORDS_ASCII
kernel w_lut WORDS VAR_LUT256
kernel d_base DELIMITERS
kernel d_lut DELIMITERS VAR_LUT256
kernel d_bytes DELIMITERS VAR_TOKENS_BYTES
CC="$CC -I../../common -DSTRINGZILLA_HEADER_ONLY=1 -DSZ_REV=\"$(git -C "$SZ" describe --always --dirty)\" -I$SZ/include -I$SZ/c"
CC="$CC $objects"
(. ../../common/run.sh)
rm -rf "$tmp"
