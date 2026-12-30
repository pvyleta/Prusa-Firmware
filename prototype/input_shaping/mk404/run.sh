#!/bin/bash
# Runs one G-code test on one firmware in MK404 and leaves trace + log in out/<name>/.
# usage: run.sh <name> <firmware.hex> <test.gcode> [setup G-code ...]
# MK404=<path to the MK404 binary> (default: MK404 in PATH). Needs xvfb-run when there is no display.
# SD=<8.3 name>: put the test file on an SD card image under that name and print it from the card
# (needs mtools).
set -e
here=$(cd "$(dirname "$0")" && pwd)
name=$1; hex=$(realpath "$2"); gcode=$(realpath "$3"); shift 3
d=$here/out/$name; rm -rf "$d"; mkdir -p "$d"; cd "$d"
XV=""; [ -z "$DISPLAY" ] && XV="xvfb-run -a"
if [ -n "$SD" ]; then
  # 128 MB: MK404's smaller images are FAT32 with too few clusters, which the firmware cannot read
  $XV ${MK404:-MK404} --sdimage Prusa_MK3S_SDcard.bin --image-size 128M > sd.log 2>&1
  mcopy -i Prusa_MK3S_SDcard.bin "$gcode" "::$SD"
  python3 "$here/make_script.py" --sd "$SD" "$gcode" script.txt "$@"
else
  python3 "$here/make_script.py" "$gcode" script.txt "$@"
fi
timeout ${MK404_TIMEOUT:-900} $XV ${MK404:-MK404} Prusa_MK3S -g none --test --stack-watch -m -f "$hex" --script script.txt \
  -t 'X_<tmc2130.step_in' -t 'Y_<tmc2130.step_in' -t 'Z_<tmc2130.step_in' -t 'E_<tmc2130.step_in' \
  -t 'X_<tmc2130.dir_in' -t 'Y_<tmc2130.dir_in' -t 'Z_<tmc2130.dir_in' -t 'E_<tmc2130.dir_in' \
  -t 'X_>tmc2130.diag_out' -t 'Y_>tmc2130.diag_out' -t 'Z_>tmc2130.diag_out' > run.log 2>&1 || echo "MK404 exit code $?"
rm -f Prusa_MK3S_SDcard.bin
tr -d '\000' < run.log | sed 's/\x1b\[[0-9;]*m//g' | grep -av "ALSA\|Duplicate\|busy:" | cut -c1-200 > clean.log
grep -a "Count X\|TIMED OUT" clean.log | tail -3
