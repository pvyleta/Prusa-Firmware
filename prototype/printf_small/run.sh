#!/bin/bash
# Firmware/printf_small.c against avr-libc's float printf in simavr (a few seconds).
# Needs gcc, avr-gcc (any; CI uses 7.3), libsimavr-dev, libelf-dev, python3. Exit status 0 if all is as expected.
set -u
cd "$(dirname "$0")"
mkdir -p out
${CC:-gcc} -O2 -o out/uartrun ../temptable/uartrun.c -lsimavr -lelf || exit 1
${AVRCC:-avr-gcc} -mmcu=atmega2560 -DF_CPU=16000000UL -Os -std=gnu11 -Wall -Wextra -DFLOAT_RANDOM=${FLOAT_RANDOM:-2000} \
  -DPRINTF_SMALL_NAME=small_vfprintf -o out/test.elf test.c ../../Firmware/printf_small.c \
  -Wl,-u,vfprintf -lprintf_flt -lm || exit 1
./out/uartrun out/test.elf > out/res.txt || { echo "simavr run failed"; exit 1; }
python3 check.py out/res.txt
