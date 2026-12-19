#!/bin/bash
# Host tests of the resonance sweep (Firmware/resonance.cpp, against stubs, see res_test.cpp)
# and of the shaper choice (Firmware/res_fit.c, against Klipper's method, see fit_test.c).
set -e
cd "$(dirname "$0")"
mkdir -p ../out/res
cp ../../../Firmware/resonance.cpp ../../../Firmware/resonance.h ../../../Firmware/adxl345.h stub/*.h ../out/res/
g++ -O2 -Wall -Wextra -DACCEL_ADXL345 -DFTS_STEPPER -I../out/res -o ../out/res_test res_test.cpp ../out/res/resonance.cpp -lm
../out/res_test
# shaper choice against Klipper's method (fit_test.c)
gcc -O2 -Wall -Wextra -DFTS_STANDALONE -DFTS_STEPPER -I../../../Firmware -o ../out/fit_test fit_test.c ../../../Firmware/res_fit.c ../../../Firmware/fts_shapers.c -lm
../out/fit_test
