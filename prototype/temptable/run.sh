#!/bin/bash
# Checks temptable.h against the old pair lookup in simavr (about 10 s).
# Needs gcc, avr-g++ (any; CI uses 7.3), libsimavr-dev, libelf-dev. Exit status 0 if all match.
set -u
cd "$(dirname "$0")"
FW=../../Firmware
mkdir -p out
# the tables and the lookup as the firmware has them, without the firmware's configuration
cp $FW/thermistortables.h $FW/temptable.h out/
: > out/Configuration_adv.h
${CC:-gcc} -O2 -o out/uartrun uartrun.c -lsimavr -lelf || exit 1
fail=0
for cfg in "5 1 2000" "247 1 2000"; do
  set -- $cfg
  ${AVRCXX:-avr-g++} -mmcu=atmega2560 -DF_CPU=16000000UL -Os -std=gnu++17 -fno-exceptions -fno-rtti -Wall \
    -DTHERMISTORHEATER_0=$1 -DTHERMISTORBED=$2 -DTHERMISTORAMBIENT=$3 -Iout -o out/test_$1.elf test.cpp || exit 1
  res=$(./out/uartrun out/test_$1.elf) || { echo "simavr run failed"; fail=1; }
  echo "$res"
  echo "$res" | grep -q "^DONE" || fail=1
  echo "$res" | grep "mismatches=" | grep -vq "mismatches=0 " && fail=1
done
[ $fail = 0 ] && echo "thermistor lookup: all tables bit-identical" || echo "FAIL thermistor lookup"
exit $fail
