#!/bin/bash
# Cuts the stepper interrupt out of the stock Firmware/stepper.cpp, unmodified, so the harness
# measures the real thing. Line ranges are checked against marker text and fail loudly if the
# file changes.
set -e
src=$1; planner=$2; outdir=$3; out=$outdir/stock_stepper_gen.inc
chk() { sed -n "$1p" "$src" | grep -q "$2" || { echo "stepper.cpp layout changed at line $1 (expected '$2')" >&2; exit 1; }; }
chkp() { sed -n "$1p" "$planner" | grep -q "$2" || { echo "planner.h layout changed at line $1" >&2; exit 1; }; }
chkp 29 'enum BlockFlag'
chkp 123 '} block_t;'
sed -n '29,123p' "$planner" > "$outdir/planner_types.h"
chk 98 'block_t \*current_block'
chk 263 'ISR(TIMER1_COMPA_vect)'
chk 306 'FORCE_INLINE void stepper_next_block'
chk 632 'FORCE_INLINE void stepper_tick_lowres'
chk 1054 '#endif // LIN_ADVANCE'
{
  echo '// GENERATED from Firmware/stepper.cpp by make_stock_ref.sh - do not edit'
  echo '#include "stock_harness.h"'
  sed -n '98,171p' "$src"
  echo 'FORCE_INLINE void isr();'
  echo 'FORCE_INLINE void stepper_check_endstops() {} // endstops are off while printing'
  sed -n '263,295p' "$src"
  sed -n '306,455p' "$src"
  sed -n '632,1054p' "$src"
} > "$out"
