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
- `../input_shaping/ci/mk404-sd-write.patch` (CI applies it too): MK404's SD card never sent the data-response token after a block write, so every
  SD write (also M28) failed in the simulator. Needed for any write test.
- `mk404-prof.patch`: (on top of the CI patches) cycle profile by GPIOR0 tag, printed as `PROF tag cycles`
  at exit; `bgcode_sd.cpp` tags decoder / input / temp writes / back-reference reads / output / keepalive.
  Use a build without FTS_STEPPER (its interrupts use GPIOR0).

MK404 notes: its default SD image has 512 B clusters, which makes every write a FAT update; use a FAT16
image with 32 KB clusters like a real card (`mformat -i img -c 64 -T 524288 -h 32 -s 32 ::`).
ScriptHost::SetTimeoutMs over about 134000 overflows to a short timeout.

## Conversion mode: the whole 4 KB window in RAM (2026-12-23)

While the printer is idle, `M1100` turns the heaters and every interrupt but the millisecond timer off and lends
the converter one block of 9 x 512 B (input + 8 window slots), from 256 B (`BG_STACK_GAP`) below the stack
pointer down. The SD cache is the text buffer. Buffers that may be lent are tagged `BG_LEND` (`Firmware/bglend.h`),
which puts them in `.noinit`, next to the free stack; the converter's own state stays in `.bss`. No restart
afterwards. What lies in the block is, by kind:

| Kind | Examples | Afterwards |
|---|---|---|
| idle | planner `block_buffer`, `cmdbuffer` except M1100's line, empty `rx_buffer`, text buffers | nothing to do |
| all zero when idle | shaper history | zeroed |
| can be rebuilt | settings and thermal model (when equal to the EEPROM), mesh | loaded or reset |
| in use, short | indices, M1100's own line | spilled to 112 B on the stack, put back |
| in use, longer (positions, shaper tables, LCD menu state) | up to 12 regions of at most 512 B | saved to `BGTMP.TMP`, read back, CRC checked |

The converter's own state lies in `m957_amp`, the scratch buffer of M957 (builds with the sensor), so it costs the daily
build no RAM.

If a saved region cannot be read back the printer restarts. If the block does not fit, the result is "not enough
RAM" (8) or "no space" (9) and nothing is converted: the AVR build has no slower fallback (`BG_GENERIC` 0; it also
takes only PrusaSlicer's heatshrink 12/4 + MeatPack with comments). 16 painted bytes above the block and a stack
pointer check at every card access stop the conversion (result 7) if the stack comes too close.

Then the interrupt masks come back, the thermal model and the fan check start afresh (they missed the pause),
heaters stay off (targets 0). The bed is held off in its PWM automaton's own off state (inverting fast PWM,
OCR0B 255): MK404 reads the bed from COM0B0, not the pin, so clearing COM0B showed it heating.

MK404: two conversions in a row with heating between, output identical, no restart, Benchy 32.5 s as before;
with a forced read-back failure it restarts and the output is still identical. Cost: +1.6 KB flash, +38 B
static RAM (`.noinit`).

With the whole window, the fast path (`decode_fast`: heatshrink 12/4 into a 512 B slot, then MeatPack ->
text, each stage with its state in registers) needs no temp file and no back-reference reads.

- CPU (simavr bench, 1 MB text): 192 -> 98 cycles per text byte.
- MK404, stock build + BGCODE: 1 MB file 43.7 s -> 10.1 s; Benchy (5.4 MB text) 245.5 s -> 54.8 s (input
  7.5 s, output 13.4 s, decoder ~34 s). Output byte-identical to libbgcode.

### Assembly and raw card I/O (2026-12-23)

- `Firmware/bgcode_asm.cpp`: hand-written loops for heatshrink (`bg_hs_run`), MeatPack -> text (`bg_mp_run`,
  with a 512 B table for bytes that are two digits) and CRC32. They run while a fixed budget of symbols or
  bytes surely fits; the C++ code handles the rest (refills, slot ends, MeatPack commands, a full buffer)
  and stays the host version. 98 -> 60 cycles per text byte (simavr bench), output identical.
- Conversion mode with contiguous files: input read with raw block reads (no CRC16; the converter checks a
  CRC32 per block), output pre-allocated (upper bound 4 x MeatPacked size, from a walk over the block
  headers), written block by block without waiting for the card to finish programming, then truncated.
  The SD cache is the 512 B text buffer, since nothing else uses it meanwhile.
- MK404 Benchy 54.8 s -> 32.4 s (input 2.8 s, output 8.6 s, decoder ~21 s), 1 MB file 10.1 -> 5.9 s,
  output byte-identical. MK404's card is never busy after a write, so the overlap only shows on a real card.


### Second pass on speed (2026-12-24)

- `bg_mp_run` now also handles comments (packing off), MeatPack commands, letters outside the 15 packed ones
  and E/space pairs, by a class from `bg_mp_pair`; only bytes at the edge of the text buffer go through the
  C++ code. `bg_hs_run` may run a back-reference up to 15 bytes over the end of a ring slot (the surplus
  is carried into the next slot), so it no longer stops 16 symbols early, and it wraps the source pointer
  only where the ring ends. simavr bench, Benchy (2.05 MB -> 5.39 MB text): 20.9 s -> 15.7 s of computing,
  62 -> 47 cycles per text byte.
- `bg_spi_tx` sends a 512 B block with a byte every 18 CPU cycles instead of polling SPIF (about 24); it
  reports a write collision (WCOL) as a write error. simavr does not model WCOL: this rests on the printer.
- MK404 Benchy 32.4 s -> 24.1 s, output identical. Flash +534 B, static RAM +0.
- Printer (fast card, 5.28 MB -> 13.26 MB text, output CRC-32 equal to the PC's in every run): 107 s ->
  85.0 s (4 runs within 0.1 s; reads 22.5 s, writes 24.3 s, the rest 38.2 s).
- Tried on the printer and dropped: multi-block writes (CMD25, a run between two input reads, with and
  without announcing the count) and erasing the output's blocks first. 9 runs, 88.6 to 93.5 s in every
  mode: reads and writes get 10 to 14 s shorter with CMD25, but ending each run costs 10 to 13 s.
- Not worth it: lookup tables in the external flash. One random read there is a command, three address
  bytes and the data over SPI, at least 110 cycles, against 3 for a table in the program flash; the whole
  text unpacking takes about 32 cycles per input byte. The same bus also serves nothing faster than 16
  cycles per byte in a stream.
- `test.sh` (CI, `proto_tests.sh` step 18): `fuzz.py` makes random files (every kind of MeatPack byte,
  references of awkward lengths and distances, odd block sizes) and decodes them with its own port of
  libbgcode; the PC fast path, the PC general path and the AVR code in simavr must give the same text, and
  damaged copies must end with a result. It found a write past the text buffer in the first assembly
  version (a buffer filled exactly to its last byte, then a byte for the C++ code).
- Left as an idea: generate the text straight into the SPI data register while a block is being sent
  (the 18 cycles per byte are idle now); roughly 2 s per MB, but a write block would stay open across
  input reads on the same bus.
