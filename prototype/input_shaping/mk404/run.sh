#!/bin/bash
# Runs one G-code test on one firmware in MK404 and leaves trace + log in out/<name>/.
# usage: run.sh <name> <firmware.hex> <test.gcode> [setup G-code ...]
# MK404=<path to the MK404 binary> (default: MK404 in PATH). Needs xvfb-run when there is no display.
set -e
here=$(cd "$(dirname "$0")" && pwd)
name=$1; hex=$(realpath "$2"); gcode=$(realpath "$3"); shift 3
d=$here/out/$name; rm -rf "$d"; mkdir -p "$d"; cd "$d"
python3 "$here/make_script.py" "$gcode" script.txt "$@"
XV=""; [ -z "$DISPLAY" ] && XV="xvfb-run -a"
timeout ${MK404_TIMEOUT:-900} $XV ${MK404:-MK404} Prusa_MK3S -g none --test -m -f "$hex" --script script.txt \
  -t 'X_<tmc2130.step_in' -t 'Y_<tmc2130.step_in' -t 'Z_<tmc2130.step_in' -t 'E_<tmc2130.step_in' \
  -t 'X_<tmc2130.dir_in' -t 'Y_<tmc2130.dir_in' -t 'Z_<tmc2130.dir_in' -t 'E_<tmc2130.dir_in' > run.log 2>&1 || echo "MK404 exit code $?"
tr -d '\000' < run.log | sed 's/\x1b\[[0-9;]*m//g' | grep -av "ALSA\|Duplicate\|busy:" | cut -c1-200 > clean.log
grep -a "Count X\|TIMED OUT" clean.log | tail -3
