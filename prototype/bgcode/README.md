# Binary G-code on the MK3S: proof of concept

PrusaSlicer's binary G-code (`.bgcode`, used by MK3.5/MK4 profiles) compresses G-code with heatshrink
(window 2^12 = 4 KB, lookahead 4) on top of MeatPack, with a CRC32 per block. The 4 KB window does not fit
in the Einsy's RAM. `Firmware/bgcode.cpp` (build option `BGCODE`, G-code `M1100 NAME.BGC`) converts the file
to plain G-code on the card instead:

- the last 1 KB of decoded (MeatPacked) bytes stay in RAM, borrowed from the idle planner buffer, plus a
  512 B input buffer; no static RAM beyond a few pointers;
- every decoded 512 B block is also written to a contiguous temp file; back-references older than the RAM
  window read just their bytes from it (`Sd2Card::readPartial`, no CRC, about 0.75 ms);
- each decoded byte goes straight through the MeatPack decoder into NAME.GCO (one pass);
- output is byte-identical to libbgcode's own decoder (`GCodeBlock::read_data`).

Files:
- `host.cpp`: PC test; `g++ -O2 -o host prototype/bgcode/host.cpp Firmware/bgcode.cpp`,
  `./host in.bgcode out.gcode [slots]` (prints card access counts).
- `avr_bench.cpp` + `bench_host.c`: exact AVR cycle count of the converter alone in simavr (I/O free), with
  a per-function profile.
- `mk404-sd-write.patch`: MK404's SD card never sent the data-response token after a block write, so every
  SD write (also M28) failed in the simulator. Needed for any write test.
- `mk404-prof.patch`: (on top of the CI patches) cycle profile by GPIOR0 tag, printed as `PROF tag cycles`
  at exit; `bgcode_sd.cpp` tags decoder / input / temp writes / back-reference reads / output / keepalive.
  Use a build without FTS_EVENT (its interrupts use GPIOR0).

MK404 notes: its default SD image has 512 B clusters, which makes every write a FAT update; use a FAT16
image with 32 KB clusters like a real card (`mformat -i img -c 64 -T 524288 -h 32 -s 32 ::`).
ScriptHost::SetTimeoutMs over about 134000 overflows to a short timeout.
