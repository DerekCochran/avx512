#!/bin/sh
# Build, verify and time against a StringZilla checkout (SZ). Other options: ../../../common/run.sh.
set -e
cd "$(dirname "$0")"
SZ=${SZ:-../../../../../StringZilla}
SZ=$(cd "$SZ" && pwd)
CC=${CC:-gcc-15}
CHECK_CC=$CC
REQUIRED_FEATURES="avx512f avx512vl avx512bw avx512dq avx512vbmi avx512vbmi2 bmi bmi2"
CHECK_CPU=../../../common/check_cpu.sh
CC="$CHECK_CC" sh "$CHECK_CPU" $REQUIRED_FEATURES || exit $?
tmp=$(mktemp -d)
flags="-O3 -march=native -falign-loops=64 $EXTRA -Wall -D_GNU_SOURCE -DSTRINGZILLA_HEADER_ONLY=1 -I$SZ/include -I$SZ/c"

# $1: variant name; the rest: sed expressions applied to copies of both backend headers.
variant() {
    name=$1
    shift
    dir="$tmp/$name/stringzilla/utf8_normalize"
    mkdir -p "$dir"
    for header in icelake.h skylake.h; do
        sed "$@" "$SZ/include/stringzilla/utf8_normalize/$header" >"$dir/$header"
    done
    $CC -I"$tmp/$name" $flags "-DKERNEL(isa)=${name}_##isa" -c kernel.c -o "$tmp/$name.o"
}
noand='s/_mm512_and_si512(bytes_u8x64, _mm512_set1_epi8(0x3F))/bytes_u8x64/'
inline='s/^STRINGZILLA_OUTLINED __mmask64 sz_utf8_normalize_lead_classify/STRINGZILLA_INLINE __mmask64 sz_utf8_normalize_lead_classify/'
variant base -e ''
variant noand -e "$noand"
variant inl -e "$noand" -e "$inline"
reload='s/(void const \*)sz_utf8_normalize_lead_lut_/OPAQUE(sz_utf8_normalize_lead_lut_)/
s/(__m128i const \*)(sz_utf8_normalize_lead_lut_ + \([0-9]*\))/(__m128i const *)OPAQUE(sz_utf8_normalize_lead_lut_ + \1)/'
variant reload -e "$noand" -e "$inline" -e "$reload"
# Fail if an edit no longer matches the checkout.
differ() {
    if cmp -s "$tmp/$1/stringzilla/utf8_normalize/$3" "$tmp/$2/stringzilla/utf8_normalize/$3"; then
        echo "no edit: $1 -> $2 in $3" >&2
        exit 1
    fi
}
for header in icelake.h skylake.h; do
    differ base noand $header
    differ noand inl $header
    differ inl reload $header
done

CC="$CC -I../../../common -DSTRINGZILLA_HEADER_ONLY=1 -DSZ_REV=\"$(git -C "$SZ" describe --always --dirty)\" -I$SZ/include -I$SZ/c"
CC="$CC $tmp/base.o $tmp/noand.o $tmp/inl.o $tmp/reload.o"
# ASM=dir keeps the objects for disassembly.
[ -z "$ASM" ] || cp "$tmp"/*.o "$ASM"
(. ../../../common/run.sh)
rm -rf "$tmp"
