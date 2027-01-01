# Sourced by each claim's run.sh, from inside the claim directory.
# Environment: CC (default gcc-14), CPUS (default "2 8" on a 9900X3D, else "0"),
#              OUT (default results.local.txt; results.txt is the committed baseline).
CC=${CC:-gcc-14}
OUT=${OUT:-results.local.txt}
model=$(lscpu | sed -n 's/^Model name: *//p' | head -1)
if [ -z "$CPUS" ]; then
    case $model in
    *9900X3D*) CPUS="2 8" ;;
    *) CPUS=0 ;;
    esac
fi

bin=$(mktemp)
trap 'rm -f "$bin" "$bin.out"' EXIT
$CC -O3 -march=znver5 -falign-loops=64 -Wall -Wextra -D_GNU_SOURCE -I../common bench.c -o "$bin"
{
    date -I
    echo "cpu: $model"
    echo "compiler: $($CC --version | head -1)"
    echo "perf_event_paranoid: $(cat /proc/sys/kernel/perf_event_paranoid)"
    for cpu in $CPUS; do
        echo "== CPU $cpu"
        taskset -c "$cpu" "$bin"
    done
} >"$bin.out" || { cat "$bin.out"; exit 1; }
cp "$bin.out" "$OUT"
cat "$OUT"
