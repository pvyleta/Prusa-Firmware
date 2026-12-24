#!/bin/sh
# Converter test without a printer: random .bgcode files (fuzz.py) through the C++ decoders on the PC (the fast
# path and the general one) and through the AVR build with its hand-written loops in simavr; each output must be
# what libbgcode's rules give (fuzz.py). Then each file with a few bytes changed: the converter must still
# return. usage: test.sh [files] [seed]. Needs g++, avr-g++, libsimavr, libelf.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
fw=$here/../../Firmware
n=${1:-60}
seed=${2:-1}
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
g++ -O2 -fsanitize=address,undefined -fno-sanitize-recover=all -o "$d/host" "$here/host.cpp" "$fw/bgcode.cpp"
avr-g++ -mmcu=atmega2560 -Os -std=gnu++17 -DF_CPU=16000000 -DBGCODE -o "$d/avr.elf" \
    "$here/avr_bench.cpp" "$fw/bgcode.cpp" "$fw/bgcode_asm.cpp"
gcc -O2 -o "$d/bench_host" "$here/bench_host.c" -lsimavr -lelf
python3 "$here/fuzz.py" "$d" "$n" "$seed"
fail=0
bytes=0
i=0
while [ "$i" -lt "$n" ]; do
    f=$d/f$i
    "$d/host" "$f.bgcode" "$f.fast" 8 > "$f.log" 2>&1 || { echo "FAIL file $i (seed $seed): PC fast path: $(cat "$f.log")"; fail=1; }
    "$d/host" "$f.bgcode" "$f.gen" 2 > "$f.log" 2>&1 || { echo "FAIL file $i (seed $seed): PC general path: $(cat "$f.log")"; fail=1; }
    (cd "$d" && ./bench_host avr.elf "$f.bgcode" "$f.avr" 8) > "$f.log" 2>&1 || true
    grep -q "^result 0," "$f.log" || { echo "FAIL file $i (seed $seed): AVR: $(grep result "$f.log")"; fail=1; }
    for k in fast gen avr; do
        cmp -s "$f.ref" "$f.$k" || { echo "FAIL file $i (seed $seed): $k output differs from the reference"; fail=1; }
    done
    # the same file with a few bytes changed: any result, but the converter must return (bench_host: "crashed")
    # and the PC decoders too
    (cd "$d" && ./bench_host avr.elf "$f.bad" "$f.out" 8) > "$f.log" 2>&1 || true
    grep -q "^result [0-9]*," "$f.log" || { echo "FAIL file $i (seed $seed): AVR on the damaged file: $(grep -v Loaded "$f.log" | head -2)"; fail=1; }
    for s in 8 2; do
        "$d/host" "$f.bad" "$f.out" $s > "$f.log" 2>&1 || true
        grep -q "^result" "$f.log" || { echo "FAIL file $i (seed $seed): PC decoder ($s slots) on the damaged file"; fail=1; }
    done
    bytes=$((bytes + $(wc -c < "$f.ref")))
    i=$((i + 1))
done
[ "$fail" = 0 ] && echo "bgcode converter: $n random files, $bytes B of G-code: PC fast path, PC general path and AVR loops = reference; damaged, each stops with a result"
exit $fail
