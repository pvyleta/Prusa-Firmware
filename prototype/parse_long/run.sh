#!/bin/sh
# Firmware/parse_long.c against the C library's strtol() on the PC.
set -e
cd "$(dirname "$0")"
out=$(mktemp)
trap 'rm -f "$out"' EXIT
cc -O2 -Wall -Wextra -o "$out" test.c ../../Firmware/parse_long.c
"$out"
