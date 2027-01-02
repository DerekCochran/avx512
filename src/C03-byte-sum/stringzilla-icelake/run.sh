#!/bin/sh
# Build, verify and time against a StringZilla checkout (SZ). Other options: ../../common/run.sh.
set -e
cd "$(dirname "$0")"
SZ=${SZ:-../../../../StringZilla}
CHECK_CC=${CC:-gcc-15}
REQUIRED_FEATURES="avx512f avx512vl avx512bw avx512dq avx512vbmi avx512vnni bmi bmi2 aes vaes sha"
CHECK_CPU=../../common/check_cpu.sh
CC="${CC:-gcc-15} -I../../common -DSTRINGZILLA_HEADER_ONLY=1 -DSZ_REV=\"$(git -C "$SZ" describe --always --dirty)\" -I$SZ/include -I$SZ/c"
. ../../common/run.sh
