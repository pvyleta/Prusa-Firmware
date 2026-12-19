#!/bin/bash
# Software I2C driver of the ADXL345 (Firmware/adxl345.c) against a simulated sensor in simavr.
# Needs avr-gcc (the toolchain from utils/bootstrap.py or AVR_GCC), gcc, libsimavr-dev, libelf-dev.
set -e
cd "$(dirname "$0")"
AVR_GCC=${AVR_GCC:-$(ls -d ../../.dependencies/avr-gcc-*/bin 2>/dev/null | tail -1)/avr-gcc}
[ -x "$AVR_GCC" ] || AVR_GCC=avr-gcc
mkdir -p out
"$AVR_GCC" -mmcu=atmega2560 -DF_CPU=16000000UL -DACCEL_ADXL345 -Os -Wall -Wextra -o out/avr_test.elf avr_test.c ../../Firmware/adxl345.c
gcc -O2 -Wall -o out/sim_adxl sim_adxl.c -lsimavr -lelf $(pkg-config --cflags --libs simavr 2>/dev/null || true)
./out/sim_adxl out/avr_test.elf
