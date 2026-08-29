#!/bin/sh
# Builds and runs the host-side tests. These don't need the PSP toolchain:
# the logic under test is plain C with no PSP dependencies.
set -e
cd "$(dirname "$0")"
CC="${CC:-cc}"
"$CC" -std=c99 -Wall -Wextra -O1 -fsanitize=address,undefined \
      -o /tmp/pkgi_test_db_parse test_db_parse.c
exec /tmp/pkgi_test_db_parse
