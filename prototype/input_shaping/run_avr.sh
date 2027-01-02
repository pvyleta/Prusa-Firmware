#!/bin/bash
set -o pipefail  # the simulator's status, not grep's
# usage: run_avr.sh <path> [shaper args...]   e.g. run_avr.sh circle 2 57 2 40.4
p=$1; shift
cd "$(dirname "$0")"
make -s out/simrun out/dump_taps out/blocks_$p.h >/dev/null || exit 1
rm -f out/avr_$p.elf
make -s out/avr_$p.elf SHAPER="${*:-2 57 2 40.4}" >/dev/null || exit 1
# EV_REPORT=1: print the event stepping counters at the end (avr/main.c ev_report)
if [ -n "$EV_REPORT" ]; then a=$(avr-nm out/avr_$p.elf | sed -n 's/^\([0-9a-f]*\) . ev_report$/\1/p'); export FTS_DUMP=$(printf '%x,6' $((0x$a - 0x800000))); fi
# STALL=1: crash detection test, pulses on the stall outputs (avr/simrun.c stall_poll)
if [ -n "$STALL" ]; then a=$(avr-nm out/avr_$p.elf | sed -n 's/^\([0-9a-f]*\) . stall_latch$/\1/p'); export FTS_STALL=$(printf '%x' $((0x$a - 0x800000))); fi
./out/simrun out/avr_$p.elf out/avr_$p.csv 2>&1 | grep -v Loaded
