#!/bin/sh
# Usage: CC=gcc-15 sh check_cpu.sh feature [feature ...]
CC=${CC:-gcc-15}

if [ "$#" -eq 0 ]; then
    echo "ERROR: no required CPU features specified" >&2
    exit 1
fi

if ! native_flags=$(LC_ALL=C $CC -march=native -Q --help=target 2>/dev/null); then
    echo "ERROR: cannot query native CPU features with compiler: $CC" >&2
    exit 1
fi

missing=
for feature do
    case $feature in
        *[!a-z0-9]*|'') echo "ERROR: invalid CPU feature: $feature" >&2; exit 1 ;;
    esac
    if ! printf '%s\n' "$native_flags" | grep -Eq "^[[:space:]]+-m${feature}[[:space:]]+\\[(enabled|disabled)\\]$"; then
        echo "ERROR: compiler did not report CPU feature: $feature" >&2
        exit 1
    fi
    if ! printf '%s\n' "$native_flags" | grep -Eq "^[[:space:]]+-m${feature}[[:space:]]+\\[enabled\\]$"; then
        missing="$missing $feature"
    fi
done

if [ -n "$missing" ]; then
    echo "SKIP: native CPU/compiler target lacks required features:$missing" >&2
    echo "No test binary was built or run (exit status 77)." >&2
    exit 77
fi
