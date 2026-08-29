#!/bin/sh
# Builds and runs the host-side tests. These don't need the PSP toolchain:
# the logic under test is plain C with no PSP dependencies.
set -e
cd "$(dirname "$0")"
CC="${CC:-cc}"
OUT="${TMPDIR:-/tmp}/pkgi-tests"
mkdir -p "$OUT"

status=0
for src in test_*.c; do
    name=$(basename "$src" .c)
    "$CC" -std=c99 -Wall -Wextra -O1 -fsanitize=address,undefined \
          -o "$OUT/$name" "$src"
    PKGI_TEST_TMPDIR="$OUT" "$OUT/$name" || status=1
    echo
done
exit $status
