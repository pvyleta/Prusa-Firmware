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
  Use a build without FTS_EVENT (its interrupts use GPIOR0).

MK404 notes: its default SD image has 512 B clusters, which makes every write a FAT update; use a FAT16
image with 32 KB clusters like a real card (`mformat -i img -c 64 -T 524288 -h 32 -s 32 ::`).
ScriptHost::SetTimeoutMs over about 134000 overflows to a short timeout.

## Conversion mode: the whole 4 KB window in RAM (2026-12-23)

When the printer is idle, `M1100` can lend the converter 4.75 KB: it turns the heaters and every interrupt but
the millisecond timer off, carves 9 x 512 B (input + 8 ring slots) and a 256/512 B text buffer out of `.bss`
and the free stack, avoiding what the SD code, the timer, serial output and the stack guard still use. The converter's own state is in `.noinit` (after `.bss`), so the
stack guard now sits after `.noinit` (`__heap_start`) and the hex leaves `.noinit` out.

No restart afterwards (2026-12-23). What is lent, in the stock build:

| RAM | why nothing needs it while converting | afterwards |
|---|---|---|
| planner `block_buffer` (1552 B) | M1100 runs only with the planner empty | nothing to do |
| command queue `cmdbuffer` (493 B) | only when M1100 is the one queued line | M1100's own line is spilled and put back |
| serial `rx_buffer` (128 B) | only when empty; receive interrupts are off | nothing to do |
| free stack (4 x 512 B) | below the converter's deepest call + 512 B | nothing to do |
| queue/planner indices, rx head/tail (22 B between those) | still in use | spilled to an 80 B buffer on the stack, put back |
| one 512 B slot: fan check state, thermal model, settings (`cs`), MeatPack state | in use | saved to the temp file before, read back and CRC checked after |

Then the interrupt masks come back, the thermal model and the fan check start afresh (they missed the pause),
heaters stay off (targets 0). If the saved slot cannot be read back (card full, pulled, broken, CRC wrong) the
printer restarts as before. The bed is held off in its PWM automaton's own off state (inverting fast PWM,
OCR0B 255): MK404 reads the bed from COM0B0, not the pin, so clearing COM0B showed it heating.

MK404: two conversions in a row with heating between, output identical, no restart, Benchy 32.5 s as before;
with a forced read-back failure it restarts and the output is still identical. Cost: +1.6 KB flash, +38 B
static RAM (`.noinit`).

With the whole window, the fast path (`decode_fast`: heatshrink 12/4 into a 512 B slot, then MeatPack ->
text, each stage with its state in registers) needs no temp file and no back-reference reads.

- CPU (simavr bench, 1 MB text): 192 -> 98 cycles per text byte.
- MK404, stock build + BGCODE: 1 MB file 43.7 s -> 10.1 s; Benchy (5.4 MB text) 245.5 s -> 54.8 s (input
  7.5 s, output 13.4 s, decoder ~34 s). Output byte-identical to libbgcode.
- If the RAM is not there (fewer than 9 slots), it falls back to the 1 KB window with the temp file.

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

