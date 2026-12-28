# Dead ends

What was tried or considered and dropped, so that nobody spends a day finding it out again. One line each, by
topic: what, why it was dropped, when, and where the detail is. "Owner" means the owner said no; do not offer it
again unasked. Add a line whenever an approach is given up.

## Motion and steppers

- Step grid at 62.5 us with dithering for tone cancelling: turns tones into equal or louder hiss. Replaced by exact
  step times (12-19, issue 12).
- `FTS_FINE` (exact times inside the grid below 8 kHz): 63 to 72 % CPU, superseded by event stepping (12-19).
- An own hardware timer for E: none is free; Timer3 would need the LCD backlight on soft PWM for about 1 point of
  CPU (12-19, issue 78).
- The step interrupt in C instead of assembly: 9.9 to 10.7 us against 6.9 us, the difference is the register save
  frame (12-19).
- More X/Y current at high speed: Owner (worried), issue 19 closed as not planned (12-18, 12-24).
- stealthChop on Z (`Z_QUIET`): 17 dB quieter, Owner said no for precision (12-19). A higher Z current: Owner, it is
  tuned for the crash stop.
- 16 microsteps on 0.9 degree motors: issue 64 closed as not planned (12-24).
- Cancelling the 1x motor tone with `M594`: its best phase swings about 100 degrees along the Y travel, so no fixed
  value works (12-19). A 4x term: feasible, at most 1.2 dBA, not built (issue 67).
- Homing that ignores a lower `M203 Z`: Owner (12-20). Tone cancelling Z at 16 mm/s: 14 pairs of `C` and
  `D` tried, none sounds quieter than off (12-25, issue 139); it acts below 14 mm/s.
- Reserving registers (`-ffixed-r2` and more) for the step interrupt: 3 to 7 points of CPU, but avr-libc's `printf`
  and `strtol` use them and would need rebuilding; Owner: too fragile (12-20, issue 130).
- 16 microsteps on X/Y for sound: no audible difference to 8 (under 1 dB) and arcs get slower (12-20, issue 64).
- Linearity correction on E for print quality: a test tower showed no difference between 0 and 90; E is set to 25
  like X/Y (12-20, issue 138).
- Stepper type switch by G-code: EEPROM and steps/mm side effects; `M350` + `M92` cover tests (12-19).
- Pressing into the end stop after the stall (stock's 48 steps) to fix homing scatter on 0.9 degree motors: does
  not fix it; lower thresholds do (12-24, issue 239).
- Firmware accel limit raised then lowered in the slicer bundle several times; ended with the stock MK3.5 profile
  ([ADR 17](decisions/0017-the-slicer-profile-is-prusaslicer-s-stock-mk3-5.md)). A higher nozzle temperature for
  flow: Owner (heat creep).
- Weighing the bed carriage by vibrating a weighted bed: the weight itself vibrates; the mass is set by hand
  (`M74 M`), default 1200 g (12-19).
- Hardware I2C for the accelerometer: the pins are under the filament sensor plug; software I2C on the MMU row
  (12-19).

## Planner

- Longer arc pieces (`M214 P1.5`) and slicer arc fitting for speed: Owner; from SD arcs tie or lose, keep arc
  fitting off (12-20).
- Lower SLOWDOWN thresholds, a float reciprocal for divisions, a planned-block pointer, eager trapezoids for the
  first N blocks: no gain (12-20, issue 131). A fixed-point planner: issue 168 closed as not planned.
- Making the stock stepper's `isr()` noinline to save register pushes: worse by 10 cycles (issue 129).

## Flash and RAM

- A faster skew fit in M45 (early stop, exact elimination): 4 s saved per calibration but results no longer
  bit-identical; left as is (12-20).
- `noinline` on the XYZ calibration's step-loop functions: changes step timing. Do not.
- Removing features from the owner's build to save flash: Owner ([ADR 4](decisions/0004-no-feature-is-removed-from-the-firmware-just-to.md)).
- Compressing strings with a dictionary: about 3 KB at best, needs a string type at 1,500 call sites and breaks
  the language tools (12-19).
- Narrower integer types: almost nothing; the flash is in about 1,600 soft-float call sites. `-fshort-enums` +28 B,
  `-Oz` +482 B, `-finline-limit=3` worse.
- Per-file size flags for the MMU and farm code: `#pragma GCC optimize` blocks LTO inlining (+58 to +298 B),
  `-fno-lto` per file +3.9 to +4.6 KB (12-19).
- `-fno-gcse`, `-fno-strict-aliasing`, `-fira-loop-pressure` for size: 1.2 KB together but 2 to 4 % slower
  interrupts and planner; left out (12-24, issue 235).
- `-ffinite-math-only`: NaN is used by the thermal model checks and mesh levelling.
- Swapping code in from the external flash: a restart per copy. Lookup tables there: at least 110 cycles per random
  read against 3.
- EEPROM defaults and the shaper fit table in the external flash: stale data would give garbage defaults; the fit
  would take about 4 s longer (12-24).
- Shrinking the new stepper's buffers: each one costs a feature or risks late ticks (12-23). Only the 262 B scratch
  of `M957` is free while not calibrating (the .bgcode converter already uses it).
- A nibble table for the SD CRC: slower than avr-libc's function (12-19).
- MMU code slimming by `noipa`, `noinline`, int16 step tables, a merged `LogicStep` switch: no gain (12-23).

## .bgcode

- Printing .bgcode directly: the heatshrink window is 4 KB, free RAM while printing about 1.3 KB (12-20).
- Multi-block SD writes (CMD25) and erase-first: measured on the printer, no gain (12-24). A second read buffer: no.
- Printing through the external flash as a buffer: wears the chip, not started.

## Process and tools

- Slower scrolling of long file names in the SD menu: the display was cold; Owner wants stock speed (12-23, issue
  175).
- A GitHub project board, an "in progress" label, the labels `enhancement` and `shelved`: Owner (12-20).
- A separate calibration firmware beside the daily build: Owner chose calibration in the daily build (12-19).
- A release with an English and a multi-language image and a slicer profile: one firmware, no profile (12-20).
- Faking a high firmware version to pass `M115 U` checks: not done; versions of 4 and above are ignored instead.
- The other open upstream pull requests: Owner, "skip the rest" (12-23).
- Deleting the stock stepper from the source: Owner, keep it as the reference (12-24).
- Borrowing from the MK3.5 firmware beyond the homing check and fan feed-forward: its thermal model, PID autotune,
  PINDA compensation and skew correction are absent or behind ours; bicubic mesh gains about 0.01 mm for 880 B RAM
  (12-23).
- CodeRabbit on closed pull requests: it does not review them; the nightly audit uses a draft pull request it never
  merges.
- An ESP32-S3 instead of the Raspberry Pi for several printers (issue 177): PrusaLink needs Linux, and the S3's USB has
  8 channels, enough for one printer or two behind a hub. Owner: a Pi Zero 2 W (12-28).
