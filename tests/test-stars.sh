#!/bin/sh
# The night sky's positions (userspace/clockface/astro.c) against published ones: the examples of
# Meeus's Astronomical Algorithms, SGP4's own test cases, an eclipse and a conjunction. The names
# and the finger on the night screen are in tests/test-face.sh.
#   sh tests/test-stars.sh          (any C compiler)
set -eu
PROJ=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
${CC:-cc} -O2 -Wall -Wextra -Werror -o "$T/astro-test" "$PROJ/tests/astro-test.c" "$PROJ/userspace/clockface/astro.c" -lm
"$T/astro-test"
