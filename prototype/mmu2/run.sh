#!/bin/bash
# MMU protocol code (Firmware/mmu2_protocol*.cpp, mmu2_crc.cpp) on the PC against a simulated MMU, with
# the address and undefined behaviour sanitizers. FW=dir tests another source tree (e.g. an old
# version), SAN= without the sanitizers.
set -e
cd "$(dirname "$0")"
SAN=${SAN--fsanitize=address,undefined -fno-sanitize=alignment}
F=${FW:-../../Firmware}
rm -rf out; mkdir -p out/src
cp -r $F/mmu2 $F/mmu2_protocol*.{h,cpp} $F/mmu2_crc.* $F/mmu2_{log,fsensor,serial,supported_version}.h stub/* mmu_test.cpp out/src/
# the firmware brings its own std::array (avr-gcc has none), and AVR structs have no padding
sed -i 's/std::array/fw::array/g; s/^namespace std {/namespace fw {/' out/src/mmu2_protocol_logic.{h,cpp}
sed -i 's/^namespace modules {/#pragma pack(push, 1)\nnamespace modules {/; s/^} \/\/ namespace modules/&\n#pragma pack(pop)/' out/src/mmu2_protocol.h
g++ -std=c++17 -O1 -g $SAN -include out/src/pre.h -Iout/src -Wno-attributes \
  -o out/mmu_test out/src/*.cpp
./out/mmu_test
