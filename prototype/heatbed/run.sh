#!/bin/bash
# Checks the bed PWM interrupt (Firmware/heatbed_pwm.cpp) against the version before its jump table
# was replaced (ref_heatbed_pwm.cpp) in simavr: same time the heater pin is high for every duty (about 20 s).
# Needs gcc, avr-g++, libsimavr-dev, libelf-dev, python3. Exit status 0 if the duty matches.
set -u
cd "$(dirname "$0")"
mkdir -p out
FLAGS="-mmcu=atmega2560 -DF_CPU=16000000UL -Os -flto -std=gnu++17 -fno-exceptions -fno-rtti -Wall"
${CC:-gcc} -O2 -o out/pinrun pinrun.c -lsimavr -lelf || exit 1
${AVRCXX:-avr-g++} $FLAGS -o out/ref.elf main.cpp ref_heatbed_pwm.cpp || exit 1
${AVRCXX:-avr-g++} $FLAGS -o out/new.elf main.cpp ../../Firmware/heatbed_pwm.cpp || exit 1
./out/pinrun out/ref.elf > out/ref.txt || { echo "simavr run failed"; exit 1; }
./out/pinrun out/new.elf > out/new.txt || { echo "simavr run failed"; exit 1; }
python3 compare.py out/ref.txt out/new.txt
