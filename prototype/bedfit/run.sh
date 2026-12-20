#!/bin/bash
# Checks the bed calibration fit of Firmware/mesh_bed_calibration.cpp against the fit before the
# flash size work (ref_fit.h) in simavr, bit for bit (about 30 s).
# Needs gcc, avr-g++ (any; CI uses 7.3), libsimavr-dev, libelf-dev. Exit status 0 if all match.
set -u
cd "$(dirname "$0")"
mkdir -p out
awk -f extract.awk ../../Firmware/mesh_bed_calibration.cpp > out/fw_fit.h
grep -q "calculate_machine_skew_and_offset_LS(" out/fw_fit.h || { echo "FAIL bed fit: not found in the firmware"; exit 1; }
${CC:-gcc} -O2 -o out/uartrun ../temptable/uartrun.c -lsimavr -lelf || exit 1
${AVRCXX:-avr-g++} -mmcu=atmega2560 -DF_CPU=16000000UL -Os -std=gnu++17 -fno-exceptions -fno-rtti -Wall \
  -Wno-unused-function -I. -Iout -o out/test.elf test.cpp fw_fit.cpp ref_fit.cpp -lm || exit 1
res=$(./out/uartrun out/test.elf) || { echo "simavr run failed"; exit 1; }
echo "$res"
echo "$res" | grep -q "^DONE" && echo "$res" | grep -q "mismatches=0," && { echo "bed fit: bit-identical"; exit 0; }
echo "FAIL bed fit"; exit 1
