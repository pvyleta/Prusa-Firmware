#!/bin/bash
# Host test of the resonance sweep (Firmware/resonance.cpp) against stubs, see res_test.cpp.
set -e
cd "$(dirname "$0")"
mkdir -p ../out/res
cp ../../../Firmware/resonance.cpp ../../../Firmware/resonance.h ../../../Firmware/adxl345.h stub/*.h ../out/res/
g++ -O2 -Wall -Wextra -DACCEL_ADXL345 -DFTS_STEPPER -I../out/res -o ../out/res_test res_test.cpp ../out/res/resonance.cpp -lm
../out/res_test
