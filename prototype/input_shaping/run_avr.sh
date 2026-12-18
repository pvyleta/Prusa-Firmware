#!/bin/bash
# usage: run_avr.sh <path> [shaper args...]   e.g. run_avr.sh circle 2 57 2 40.4
p=$1; shift
cd "$(dirname "$0")"
make -s out/simrun out/dump_taps out/blocks_$p.h >/dev/null
rm -f out/avr_$p.elf
make -s out/avr_$p.elf SHAPER="${*:-2 57 2 40.4}" >/dev/null || exit 1
./out/simrun out/avr_$p.elf out/avr_$p.csv 2>&1 | grep -v Loaded
