#!/bin/sh
# Build, verify and time. Options are environment variables, see ../common/run.sh.
set -e
cd "$(dirname "$0")"
REQUIRED_FEATURES="avx512f avx512bw avx512vl avx512vbmi avx512vbmi2 bmi bmi2 lzcnt"
CHECK_CPU=../common/check_cpu.sh
. ../common/run.sh
