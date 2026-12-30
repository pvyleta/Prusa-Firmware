# Input shaping for the 8-bit MK3S: fixed-time-slice stepper prototype

This directory holds the design notes, the stand-alone harnesses and the simulator tests of the
stepper behind the build option `FTS_STEPPER`.

**State since issue 201 (December 2026):** `FTS_STEPPER` is one stepper. Every X / Y step is made
at its exact time by its own timer interrupt ("event-driven stepping", once the option
`FTS_EVENT`), and every move runs on it: printing, homing, probing, calibration and the moves of a
power panic (once the option `FTS_HOMING`). Such a build has no stock stepper interrupt. Removed
with that: the first step stage, a 16 kHz fixed-rate DDA, its refinement `FTS_FINE`, and the
hand-over between the two steppers. The numbers below that were measured on the grid or with the
hand-over are kept as the record of how the design got here, and say so.

## The idea

The stock stepper interrupt is event driven: every interrupt is one step of the fastest axis,
and the interrupt itself works out the trapezoid, the timer value and linear advance. An input
shaper has to add delayed copies of the motion, which does not fit that structure. Marlin's AVR
shaper solves it by remembering the time of every single step for the length of the delay,
which is why it is RAM hungry, limited to ZV and slows the step rate.

This prototype turns the stepper around into three small stages:

1. **Generator** (once per millisecond): turns the planner's trapezoid blocks into the
   distance each axis covers in this millisecond, in 1/256 step. Every axis follows the
   dominant one by a ratio worked out once per block, and the block end hands on exactly
   what is left, so every block adds exactly its step count. (An earlier version handed on
   whole steps per millisecond. A speed of 2.8 steps per millisecond then left the generator
   as 3, 3, 3, 2, ... steps, which was audible on the real printer, most of all on diagonals.)
2. **Shaper** (once per millisecond): a delay line of those per-millisecond distances, two
   bytes per axis and millisecond. Any shaper is a handful of taps into that delay line, each
   two 8 x 8 bit multiplies and adds. The tap weights sum to exactly 256 and the part of the
   sum that cannot be handed on yet is kept for the next millisecond, so the output contains
   exactly the same number of steps as the input. X and Y get their own shaper; Z and E get a
   plain delay equal to the shapers' centre, so all four axes stay in step.
3. **Steps** (once per millisecond, then one interrupt per step): the shaped step count of the
   millisecond is spread evenly over it, each step at its exact time (see "Event-driven
   stepping" below; the first version used a fixed-rate DDA with 16 slots per millisecond).
   The sub-step phase is carried across milliseconds and through direction changes, so no step
   is gained or lost.

Because the shaper works on step counts per millisecond and not on individual steps, its cost
does not depend on the step rate, and a stronger shaper only costs a few more taps:

| Shaper | taps per axis |
| --- | --- |
| ZV | 3 |
| MZV, ZVD, EI | 5 |
| 2HUMP_EI | 7 |
| 3HUMP_EI | 9 |

## Files

- `../../Firmware/fts_core.[ch]`: the core (generator, delay lines and taps, segment queue,
  the step times of a tick). Plain C, the same source is used on the host, in the AVR harness and in the firmware.
- `../../Firmware/fts_shapers.[ch]`: shaper definitions (same pulse definitions as Klipper)
  to integer taps.
- `host/`: block generator that mimics `planner.cpp`, host harness, analysis scripts.
- `../../Firmware/fts_event_avr.h`: the step interrupts, used as they are by the firmware and by the
  AVR harness.
- `avr/main.c`: ATmega2560 harness with the firmware's Timer1 wiring.
- `avr/simrun.c`: simavr runner. Logs every step edge and times the interrupts exactly.
- `mk404/`: tests of the whole firmware in the MK404 printer simulator (see below).
- `avr/stock_ref/`: harness around the stock stepper interrupt, cut out of
  `Firmware/stepper.cpp` by line numbers, once the reference for CPU load and for the path. The
  line numbers no longer match the file: it does not build at present.

## Running it

Needs `gcc`, `python3` with numpy and scipy, `avr-gcc`, `libsimavr-dev` and `libelf-dev`.

```
make                 # host harnesses for the test paths ring, ringxy, square, circle, fast
make report          # shaper quality tables
./run_avr.sh circle 2 57 2 40.4     # AVR run: MZV on X at 57 Hz and on Y at 40.4 Hz
./out/sim_circle 2 57 2 40.4 out/circle_host.csv
python3 host/compare_fine.py out/circle_host.csv out/avr_circle.csv 8
```

Shaper numbers: 0 none, 1 ZV, 2 MZV, 3 ZVD, 4 EI, 5 2HUMP_EI, 6 3HUMP_EI.

## Results of the first version, with the 16 kHz DDA (ATmega2560 at 16 MHz in simavr, avr-gcc 7.3 -Os -flto)

CPU time taken by the stepper, interrupt entry to return:

| Test path | Stock interrupt, no shaping | This core, MZV on X and Y |
| --- | --- | --- |
| ring: 60 mm on X at 150 mm/s (15 kHz) | 32 % mean, 36 % worst 10 ms | 28 %, 28 % |
| square: 40 mm perimeters at 100 mm/s with E | 33 %, 39 % | 31 %, 34 % |
| circle: 0.5 mm segments at 80 mm/s, X Y Z E | 26 %, 38 % | 39 %, 43 % |
| fast: 200 mm travels at 300 mm/s (30 kHz) | 42 %, 54 % | 30 %, 32 % |
| fast at 200 steps/mm (60 kHz) | not possible, capped at 40 kHz | 26 %, 28 % |

The stock numbers are without linear advance activity and without endstop checks, so they are
a lower bound. The new core's numbers are with the generator working in 1/256 step; with whole
steps per millisecond (the first version) they were 5 to 8 points lower (circle 31 %, fast
25 %), and the 60 kHz row is still from that version. The producer has not been tuned since:
most of the added time is 32 bit arithmetic that avr-gcc 7 handles poorly.

Longest time with interrupts off: stock 63 to 85 us; this core 12 us in the step interrupt and
about 25 us at the millisecond boundary.

Size of the core on the AVR: about 3.0 KB of flash and 450 bytes of RAM (256 of them the
delay lines). The stock interrupt it would replace is 5.4 KB plus 2.0 KB of speed tables.

Correctness:

- Step counts are exact on every test path, with every shaper.
- The AVR run produces the same steps in the same order as the host model, within 7 us.
- Without a shaper the path is the same as the stock interrupt's within one step.
- The integer 1 ms taps match the ideal shapers within about 0.5 percentage points of
  residual vibration over 0.7 to 1.3 times the tuned frequency (`make report`).

## In the firmware (build option `FTS_STEPPER`)

`cmake -DFTS_STEPPER=ON` builds the firmware with this stepper in place of the stock one. The
default is OFF: that build is the stock stepper, with the same code as before.

- Every block runs on the time-sliced path. Blocks planned while homing or probing are flagged
  `BLOCK_FLAG_FTS_DIRECT` and run unshaped and undelayed (see "Homing and probing" below).
- Timer1 runs free: `TIMER1_COMPA` steps X, `TIMER1_COMPC` steps Y, `TIMER1_COMPB` is the tick
  boundary with the Z and E steps and the producer.
- `st_synchronize()` also waits for the pipeline. `quickStop()` drops what is in the pipeline;
  `count_position` stays exact.
- `M960 [S0|1] [T<type>] [X<Hz>] [Y<Hz>]` sets the shaper (types 0 none, 1 ZV, 2 MZV, 3 ZVD,
  4 EI, 5 2HUMP_EI, 6 3HUMP_EI). `S0` turns the shaping off and keeps the type and frequencies;
  print moves stay on the time-sliced path, with pressure advance. `M500`
  stores the settings in EEPROM (also the Settings menu); X and Y take 0 (none) or 5 to 500 Hz.
- These builds have no linear advance in the stock interrupt (`LA_STOCK`) and no conversion of LA 1.0
  K values (`LA_NOCOMPAT`).
- Linear advance (`M900 K`, the LCD Tune menu, power panic resume) becomes pressure advance in
  the generator, the way Klipper does it: E gets an extra offset of K times its speed, with
  the same K and on the same blocks as stock LA 1.5 (planner `use_advance_lead`: extruding XY
  moves, no retracts, no Z hops). The speed is averaged with a 40 ms triangle (`FTS_PA_HALF` each side, `M572 W`, Buddy and Klipper's
  default smooth time) centred on the delay of E, so every axis is delayed by at least 20 ms
  (also without a shaper). The averaged speed is a running sum over the delay line, so the
  advance is exactly zero again once E stops: net E steps do not change, whatever K was on the
  way. A change of K takes effect when the next block starts, without a stop; the advance moves
  at most 20 steps per ms (what that holds back keeps the
  pipeline busy until it has come out and passed the segment queue, so `st_synchronize()`
  waits for it; before #78 the last up to 8 ticks of it could be dropped at a large K). K is capped at 1 s (stock accepts up to 10). Measured: host model
  and simavr exact on every path; lead within 2.75 steps of K x averaged speed (K 0.05); in
  MK404 (print test, K 0.05, MZV) same net E as stock, lead 35 steps against 33 for stock LA
  1.5. Cost: +1.2 KB flash, +96 B RAM (E keeps a 64-tick delay line for the window); the producer takes about 20 us more per ms while it
  advances (+2.5 % CPU), nothing with K 0.

Size of the English MK3S build (with pressure advance, 2026-12): 248,616 B flash and 5,930 B static RAM with `FTS_STEPPER`, against
237,406 B and 5,183 B without.

## Tests in MK404

MK404 runs the complete firmware on a simulated Einsy. `mk404/run.sh` runs a G-code file,
waits for every `ok`, and traces the step and dir pins of the four drivers;
`mk404/vcd_tool.py` compares two traces.

```
# MK404: https://github.com/vintagepc/MK404 (cmake build, eeeaaf3 or later for --stack-watch;
#   with a recent g++ add -DBUILD_WERROR=0)
export MK404=/path/to/MK404
cd mk404
./run.sh stock_print ../../../build/build_gen/MK3S/MK3S_ENGLISH.hex tests/print.gcode
./run.sh fts_print   <FTS build>/build_gen/MK3S/MK3S_ENGLISH.hex    tests/print.gcode "M960 T2 X57 Y40.4"
python3 vcd_tool.py compare out/stock_print/Prusa_MK3S_VCD.vcd out/fts_print/Prusa_MK3S_VCD.vcd
python3 vcd_tool.py ringing out/fts_print/Prusa_MK3S_VCD.vcd X 57
```

Results, stock firmware against the `FTS_STEPPER` build:

| Test | Result |
|---|---|
| `print.gcode` (two layers, extrusion, retractions, E resets, Z hops), no shaper | same step count on X, Y, Z and E, XY path within 1 step of stock |
| same with MZV (57 / 40.4 Hz) and with 3HUMP_EI | same final position on all axes, corners rounded by up to 40 um and 90 um |
| `home_between.gcode` (print moves, `G28`, print moves, `G28`), with and without shaper | same step counts, same positions, both hand-overs work |
| `crash.txt` (X stall in the middle of a move) | crash detection, re-homing and recovery run as on stock |
| `power_panic.txt` (SD print of `power_panic.sd.gcode` at 80-100 mm/s, power cut, reset, automatic recovery), with MZV | saved X/Y/E = where the motors stopped, to the step, on stock, FTS and FTS_FINE; the print recovers and ends where it should; the handler takes 164 ms as on stock |
| `power_panic_arc.txt` (power cut on a circle of 0.4 mm moves at 45 mm/s, absolute E with a `G92 E0` every 4 moves), with MZV | the print resumes from the move the motors were in (file position in the recovery's `M26`), with E in that move's frame, as on stock. Before the fix FTS resumed 0.7-1.0 mm (2-3 moves) further on, with E up to 0.35 mm off |
| `arc_resume.txt` (two crashes in a chain of r = 5 `G2`/`G3` arcs with another `M204` behind each), stock | the resumed arc goes on where it stopped, cut into other pieces (9 instead of 14): motors within 0.026 mm of the path. Before the fix (issue 262) they skipped part of the arc and cut across it, 0.117 mm off |
| `tmc_eeprom.txt` (motor currents and X chopper config poked into EEPROM at 0x0C0F and 0x0C18 before boot), `tmc_blank.txt` (none) | `M913` and the chopper config in RAM show the stored X 22/20, Y 24/24 and sync 5; Z and E currents the menu cannot write (iRun 40, iRun 0) and a blank EEPROM give the compile-time defaults |
| `ring_x.gcode` (60 mm at 150 mm/s, 2500 mm/s^2), ringing left at 57 Hz | stock 45 um, new path without shaper 27 um, ZV 1.2, MZV 0.6, ZVD 1.4, EI 3.1, 2HUMP_EI 1.5, 3HUMP_EI 3.9 um |
| `ring_y.gcode`, ringing left at 40.4 Hz | stock 76 um, without shaper 54 um, MZV 0.3 um |

The ringing figures come from a simulated resonator fed with the traced steps, not from a
real frame.

## Stack depth and a newer compiler

Measured in MK404 with a local stack low-water tracker, during a fast SD print (6,600 lines, 200 mm/s
travel, LCD menu in use). The MK3S has 8,192 B of RAM, the stack grows down from the top.

| build | static RAM | deepest stack while printing | RAM never touched |
|---|---|---|---|
| stock, avr-gcc 7.3 | 5,817 B | 764 B | 1,610 B |
| FTS_STEPPER, avr-gcc 7.3 | 6,337 B | 1,022 B | 832 B |
| stock, avr-gcc 15.3 | 5,815 B | 529 B | 1,847 B |
| FTS_STEPPER, avr-gcc 15.3 | 6,333 B | 767 B while printing, 888 B once in `M960` | 970 B |

The simulator only sees the paths its runs take. `ci/stack_check.py <build directory>` (CI: part 1 of `sim-run`,
on the daily build) links the build once more with GCC's stack usage and call graph output and fails when a single
function takes more than 300 B, or more than its own limit in the script's `ALLOWED` list. It also prints the largest
frames and the deepest path under `main` and every interrupt; those paths are upper bounds and are not checked.

Issue #8 (2026-12-19), measured with `ci/sim_tests.py` (all 12 MK404 runs, avr-gcc 7.3, English build).
Z and E only need a delay to the centre of the X/Y shapers, so they keep two taps instead of
ten, and Z's delay line is 32 ticks instead of 64. (E's line stays 64 ticks since pressure
advance, #39: its averaging window reaches 20 ticks beyond E's delay. The numbers below are
from before that, which added 64 B to the static RAM.) `M960` rounds the tap weights without a
64-entry float table on the stack, which was the deepest point of the whole run:

| FTS_STEPPER build | static RAM | deepest stack | RAM never touched |
|---|---|---|---|
| before | 5,996 B | 951 B (in `M960`) | 1,244 B |
| after | 5,834 B | 767 B (while printing, same as stock: 766 B) | 1,590 B |

Taps and step traces are identical: `fts_compute_taps` gives the same taps for 7,497 shaper
configurations (all types, 5 to 500 Hz), and the host model gives identical step traces on all
5 paths for all shapers, also with FTS_HARMONICS. Flash +520 B, producer +1.5 to
1.8 us per tick in the simavr harness (about 1 %).

avr-gcc 15.3 (built from the gcc-15 branch against the distribution's binutils 2.26 and avr-libc 2.0.0):

- needs the one-line change in `mmu2_reporting.cpp` (a `constexpr` pointer made from a cast),
- hits an internal compiler error in `SdBaseFile::open` (a peephole in `avr.md` accepts a symbol where
  the instruction wants an integer); the build here used a compiler with that peephole restricted to
  integer constants,
- flash: 237,466 B stock and 245,110 B with FTS_STEPPER, which is 2.7 KB and 2.3 KB more than 7.3;
  with `FW_SIZE_OPT=2` the FTS build is 232,550 B against 232,026 B,
- the shaping producer is 12 to 15 % faster in the simavr harness (circle: 167.6 to 147.1 us per tick),
  the step interrupt is unchanged,
- step traces of `print.gcode` and `home_between.gcode` in MK404 are identical to the 7.3 builds.

## Exact step times on the grid (`FTS_FINE`, removed)

The DDA worked on a 62.5 us grid, so each step was rounded to it. With the tone cancelling of
`FTS_HARMONICS` (M594) that rounding mixed with the step shifts and made new tones at low
speed (438 Hz at 30 mm/s in MK404, 440 Hz on the printer). `FTS_FINE` timed X and Y steps
below 8 kHz inside their slot. It cost more CPU than event-driven stepping (circle 72 % against
37 % in the worst 10 ms) and was never tried on the printer; it was removed with the grid. In
MK404, Y at 2, 3 and 5 kHz (`mk404/tests/tone_y*.gcode`, `mk404/tone.py`, 1/1000 step):

| steps/s | grid, no M594 | exact, no M594 | grid, M594 C150 | exact, M594 C150 |
|---|---|---|---|---|
| 2000 | rms 1.3 | rms 2.5 | rms 33.1, 1000 Hz 19.1 | rms 2.9, top tone 1.4 |
| 3000 | rms 53.6, 1000 Hz 55.6 | rms 4.2 | rms 54.1, 438 Hz 21.3 | rms 4.5, top tone 1.3 |
| 5000 | rms 90.2, 1000 Hz 87.3 | rms 7.4 | rms 89.6, 375 Hz 47.0 | rms 7.6, top tone 2.6 |

## Event-driven stepping (once the option `FTS_EVENT`, now what `FTS_STEPPER` is)

No fixed-rate DDA at all ("interrupt to interrupt"): once per 1 ms tick, compare B turns the next
segment into n steps per axis, the first at t1 after the tick start, then every dt (1/256 timer
count, a reciprocal table, no division), and queues them 1 ms ahead. X steps from compare A, Y from
compare C, each a hand-written interrupt with one step per entry (5.1 us); Z and E from compare B,
a few at a time. Code: `Firmware/fts_event_avr.h`, used as is by the firmware and by this harness.
With `FTS_HARMONICS` it shifts every step (M594), see below.

simavr, MZV, worst 10 ms of stepper CPU: ring 25 %, circle 37 %, fast 44 %, diag 45 %, fast circle
48 %, 200 mm/s on X and Y with ~4 kHz E (`diagmax`) 54 %, E alone at the unload speed of 32.7 kHz
(`eunload`) 39 %. Every X / Y step within 0.15-0.9 us rms of its exact time; up to about 10 us when
X and Y fall due together. Step counts equal to the host model on all paths (`ci/proto_tests.sh`
steps 1 and 2).

What the firmware part adds (stepper.cpp):
- A tick is counted into the position when it is planned, 1-2 ms before its steps:
  `st_get_position` takes off the steps still queued, and a quick stop (crash, pause, power panic)
  drops them and takes them off the position, so the saved position is the motors'.
- Nothing bursts to catch up: a tick boundary more than 0.5 ms late, or the step interrupts being
  masked, moves every queued time later as a whole. The temperature manager and the soft PWM are
  held off for as long as compare B is masked: let in earlier, the temperature manager (about 1.4 ms)
  made the next tick late, a pause heard as a click (issue 75). Power panic is held off during the
  tick boundary only.
- `st_synchronize` waits until the event queues are empty too.

Cost against the grid stepper when it was added (avr-gcc 15): +4,002 B flash, +218 B RAM. MK404: all 28 checks of
`ci/sim_tests.py` pass with it, pressure advance (M900 K) included (1,286 B of stack never touched).
On the printer since 2026-12-19 (with `FTS_HARMONICS`, test build 12: stepper branch 6bf7d862, avr-gcc 15):
motion and sound tests without filament, no print yet; see below for the sound results.
Known limit: when other code holds all interrupts off, the X / Y steps that fell due meanwhile come
out right after, about 2.5 us apart (`-DEV_STRESS=<us>` tests this). In MK404 print runs none did.
`M960` reports, and then clears, how often this happened since its last report: X / Y steps made
more than 20 us late, time line shifts (of them at a resync), ticks held back, and the latest tick
boundary and resync. The harness checks that all of these stay 0 (`run_avr.sh` with `EV_REPORT=1`).

### Tone cancelling (M594) with event stepping (`FTS_HARMONICS`)

Every X / Y step at the time the ideal position crosses its cell boundary shifted by the M594
table, the same thing the grid DDA did but without the 62.5 us grid. Per tick
(`ev_hc_axis` in `fts_core.c`): the shifts so far add up to a difference of two table values, so
the number of steps follows from the phase with one table look-up, and the phase, the electrical
index, the reversal and the speed band (F/S/H, one axis per tick) carry over exactly as in the DDA.
The steps of a tick are no longer evenly spaced: step k + 1 comes `dt - dd[j] q` after step k
(`q = gain dt / 4096`), which the step interrupt works out with two 8 x 8 bit multiplications. A
tick with two steps gets its one spacing exactly; a step that a reversal or a change of the gain left
behind the axis is made at once.

- Host test `make evhc_test` (random speeds up to the fastest, reversals, gain changes, 79 M steps):
  every step within 0.38 us of its ideal time (rms 0.06 us), steps exact at every stop.
- simavr: the AVR makes the host model's steps at their times (`ci/proto_tests.sh` step 8). A
  shifted step takes 8.9 us instead of 5.5. Worst 10 ms of stepper CPU with the table on at every
  speed: circle 46 %, a 200 mm/s print move on the diagonal with its extrusion (`diag200`, 141 mm/s
  per axis) 58 %, 220 mm/s diagonal 60 %, a travel with X and Y both at 200 mm/s (`diagtravel`) 60 %,
  the same with ~4 kHz E (`diagmax`, more E than the hot end can melt) 71 %, 300 mm/s on one axis
  (`fast`) 66 %. With the speed band of `hc_gate_setup.h` (off from 1700/256 steps per ms): 46-57 %.
  The band limit H is per axis speed, so a 200 mm/s diagonal stays below H150.
- Where the time goes (see "CPU time of the tick" below): the X / Y step interrupts (about 36 % at
  200 mm/s on both axes) and the 1 ms tick in compare B (now about 23 %, the same at any speed).
- MK404, Y with `M594 Y C150 D11 R1` (`mk404/tone.py`, biggest extra tone in 1/1000 step at
  2 / 3 / 5 kHz): event 1.3 / 1.3 / 1.7, FTS_FINE 1.5 / 1.3 / 3.0, 62.5 us grid 19 / 21 / 48. The 2x
  shift comes out at 149.6-149.9 of 150. All 34 checks of `ci/sim_tests.py` pass
  (power panic and pressure advance included).
- Cost against `FTS_EVENT` alone (avr-gcc 15): +4,202 B flash (when added; since #58, #59 and #62 the English
  build only fits with `FW_SIZE_OPT=1`, 6,140 B free),
  +279 B RAM (12 bytes per queued tick instead of 8, M594 tables); 1,004 B of stack never touched in
  MK404. The other builds are byte-identical.
- On the printer (test build 12, 2026-12-19, motion without filament, microphone next to the printer):
  `M594 Y C100 D8 R1` with no speed band, Y total level off / on in dB: 30 mm/s -75.8 / -76.6, 40 -72.9 / -77.7,
  50 -46.2 / -67.3, 60 -62.5 / -76.3, 80 -70.2 / -76.2, 100 -60.0 / -61.8, 130 -64.5 / -64.2. The low-speed tones of the
  62.5 us grid are gone; the 1x tone at 100 mm/s (310 Hz) is now the loudest and C / D cannot reach it.

### CPU time of the tick (compare B)

Profiled with `FTS_PCPROF=18` (`avr/simrun.c` writes `pcprof.txt`, the cycles per program address
inside compare B). Before the changes below, the 1 ms tick took about 400 us per ms at any speed,
the tick boundary alone 100 us of it. What helped (simavr, worst 10 ms, table on at every speed,
diagmax / diagtravel / diag200, with the firmware's flags `-mrelax -fno-split-wide-types
-mcall-prologues`):

| change | CPU after |
|---|---|
| before | 83.2 / 72.3 / 70.8 % |
| an axis without a shift in use (gain 0, all-zero table) takes the plain path in the boundary | 84.2 / 73.2 / 71.9 % (with the speed band: -2 to -9 points) |
| 16 and 24 bit arithmetic in `ev_hc_axis`, normalising in `ev_times` without a loop | 81.8 / 71.1 / 69.2 % |
| the four axes of `fts_event_boundary` written out (a constant axis: direct addresses, no pointers on the stack) | 79.0 / 68.2 / 66.2 % |
| the same for `fts_produce` | 76.1 / 65.0 / 63.2 % |
| ... and for `gen_share` | 75.1 / 64.2 / 62.3 % |
| `MULSU` in `fir_axis` | 74.6 / 63.8 / 61.8 % |
| `gen_out` and `ev_hc_axis` inlined | 70.7 / 60.2 / 57.7 % |

Every step time and count is unchanged: the new `ev_times` gives the same values as before for every
m and phase (checked exhaustively on the host), and `ci/proto_tests.sh` passes. Cost: +1,824 B flash
on `MK3S_ENGLISH` with `FTS_EVENT` + `FTS_HARMONICS` (`FW_SIZE_OPT=1`, 6,204 B left), RAM unchanged.

Compiler options do far less: `-O2` / `-O3` on the whole core gave 81.4 / 80.3 % (from 83.1) for
+2.8 / +4.6 KB, and on the hot functions only 81.1 / 80.7 % for +2.6 / +4.1 KB. Without
`-mcall-prologues` about 1 point. The X / Y step interrupts themselves (5.5 us, 8.9 us shifted) are already
close to what the AVR can do.

### E steps (issue #78)

E steps come from compare B, the same interrupt as the 1 ms tick. Until #78 every E step paid for a whole
entry: the frame with all registers and `ev_compb` with interrupts on, about 16 us. 4.5 kHz of E (`diagmax`)
cost about 10 points against the same moves without E (`diagtravel`). About a third of that was the entries,
the rest is per-tick work that any moving axis costs (`ev_times`, `gen_share`, queueing).

`__vector_18` now has a fast path (`FTS_EVENT_EFAST`, on by default): with Z idle, the tick boundary more
than 31.5 us ahead, E's next step more than `EV_EZ_EARLY` (100 us) ahead and no X / Y step waiting, it
makes the due E step and sets the next compare in assembler, with interrupts off like the X / Y interrupts
(about 7 us, 115 cycles, for a step). A waiting X / Y step (its compare flag set: compare B has priority
over compare C only by vector order) sends the entry to the full path, which lets it in after about 2 us:
without that check an X step, this path and a Y step could hold a Y step up for over 20 us (seen with M594
always on, `diagmax`). That check costs 0.4 to 0.7 points (`diagmax` 50.4 -> 51.0 %, with M594
68.0 -> 68.7 %). Everything else, the first step of each E tick and fast E batches (filament unload) included,
goes through the full path as before. The fast path never takes E's next tick from the queue: that tick
starts at the next tick boundary or later (it was planned `EV_AHEAD` = one tick ahead), so after E's last
step of a tick the next compare is simply the boundary.

simavr, MZV, worst 10 ms, avr-gcc 15.3 with `-mrelax -fno-split-wide-types -mcall-prologues`:

| path | event | event + M594 always on |
|---|---|---|
| `diagmax` (X, Y 200 mm/s + 4.5 kHz E) | 53.7 -> **50.4 %** | 70.7 -> **68.0 %** |
| `diag200` (200 mm/s print diagonal + E) | 44.4 -> 42.7 % | 57.7 -> 56.3 % |
| `circle` | 37.9 -> 37.6 % | 45.9 -> 45.7 % |
| `eunload` (E alone, 32.7 kHz) | 38.6 -> 38.5 % | 40.0 -> 39.2 % |
| `diagtravel` (no E) | 43.0 -> 43.2 % | 60.2 -> 60.4 % |

Step counts and directions as in the host model, X / Y timing within 8 us, no late steps; E timing
unchanged within a few us (it was and is up to 100 us early, `EV_EZ_EARLY`). Flash +204 B, RAM unchanged.

### Inline multiplications (issue #84)

`ev_times` (three 16 x 16 -> 32 bit products per moving axis and tick) and `gen_share` called
`__umulhisi3`; `fts_mul16` does the product inline with four `MUL` (18 cycles), and `ev_recip_norm` is
inlined. The products are exact, so every step time is the same as before (the harness compares every
step with the host model). simavr, worst 10 ms, same setup as above, before -> after:

| path | event | event + M594 always on |
|---|---|---|
| `diagmax` | 51.0 -> 50.1 % | 68.7 -> 67.8 % |
| `diag200` | 43.2 -> 42.2 % | 56.7 -> 55.7 % |
| `diagtravel` | 43.5 -> 42.9 % | 60.8 -> 60.2 % |
| `circle` | 38.0 -> 37.0 % | 46.0 -> 44.9 % |

Flash +302 B (`FTS_EVENT`), +276 B (with `FTS_HARMONICS`), +68 B (`FTS_STEPPER` only); RAM unchanged.
Without inlining `ev_recip_norm` it is +134 B and about 0.3 points less.

Not possible: a compare channel of its own for E. Timers 3, 4 and 5 all drive PWM (fans, heater, beeper,
motor current) in 8-bit modes, none runs free as a 16-bit time base, and Timer1 has no fourth channel.

## Homing and probing on this path (issue 201; first behind the option `FTS_HOMING`)

Blocks planned while the end stops are checked run on the time-sliced path too:
`G28`, `G80` and the selftest's axis moves. There is no hand-over to the stock interrupt, which is not built. Simulator-tested. On the printer (issue 201) homing, `G80`, a dry
print, a crash and the selftest passed with the build that still had the option `FTS_HOMING` and the hand-over code; with the tree without them the
selftest, homing, `G80`, `M45` and, with `FAST_POWER_PANIC`, power cuts with a cold nozzle passed ([results](../../docs/dev/printer-results.md)).

- **The checks** are those of the stock interrupt (`stepper_check_endstops()`), made by the step that would
  run into the stop, with interrupts off. X and Y: the step interrupts read the stall output right before
  the step edge (2 cycles before it); the second stalled step in a row while `enable_endstops()` is on
  calls `ev_hook_stall()` (assembler frame `ev_stall_call`, 19 B of stack plus the function's). Z: `ev_z_axis()`
  asks `st_fts_z_endstop()` before every step (PINDA and stall output going down or while
  `enable_z_endstop()` is on, stall output going up). As in the stock interrupt the step after the second
  sample is still made, so the motors stop at the very step they stop at there.
- **The stop** (`ev_halt()`): the steps left in the ticks of X and Y are set aside, their interrupts and Z
  take nothing more, no tick is planned (`ev_stop`). At the next tick, outside the producer (where a crash
  may stop the print too), `fts_ev_flush()` and `fts_flush()` drop the rest: the planned steps come off
  `count_position`, the pipeline is emptied and the block the generator is in is discarded. Until then
  `st_synchronize()` waits and no new block is taken. A block the generator started after the one that hit
  the stop goes with it; homing and probing wait for each move.
- **Z without its delay** (`fts_z_direct()`): Z is delayed to the centre of the X / Y shapers. A move of Z
  alone from rest needs none, and with the delay `G80` 7x7 took 55.5 s in MK404 instead of 37.6 s (every Z
  move started a delay late and was waited for 72 ms after its last tick). Such a move now runs undelayed,
  a block that moves another axis then waits for Z to arrive (a stop anyway: Z jerk), and `fts_busy()` looks
  at the segment queue itself instead of counting 8 ticks more. `G80` 7x7: 40.7 s.
- **Shorter waits around each move** (`G80` 7x7: 38.5 s in MK404, the same mesh and steps):
  - A start from rest: the first tick is planned as soon as it is produced and starts 0.3 ms later
    (`EV_START`), not at the next tick boundary and then 1 ms ahead, and a homing or probing move is taken
    when it is planned, not at the next tick (`fts_ev_kick()`): about 2 ms per move, 7 moves per point.
  - The end of a shaped move is waited for up to the longest tap of the shaper (`tap_len`: 35 ms at MZV
    57 / 40.4 Hz, and the pressure advance window while E is advanced), not for the whole delay line of 64 ms:
    33 ms per point. This holds for every wait for the motors (`M400`, the end of a travel). What a tap has read may
    stay in the lines, so a change of the shaper clears them (`make drain_test`).
  - What is left against the 37.6 s: the 0.2 mm lifts follow the exact ramp, which the stock interrupt runs ahead of
    (55 instead of 47 ms), and the first step comes after half a step of distance.
  - Time: at a start from rest the temperature manager and the soft PWM are held off only while the tick is
    planned (`ev_plan_tick()`), as at every tick boundary. A producer tick with a shaper change pending takes at most 108.5 us
    (101.4 us without one), the start from rest that makes the change 229.9 us, once per change (simavr,
    `make bench_exc`); interrupts stay on meanwhile.
  - Cost: about 0.6 KB flash, 1 B RAM.
- **Homing and probing moves unshaped** (`BLOCK_FLAG_FTS_DIRECT`, `fts_z_direct(3)`): a block planned while
  homing or probing (`st_fts_block_direct()`: the blocks the stock interrupt ran) moves every axis undelayed and
  unshaped. Shaped, each of the five moves of an X or Y home started about 10 ms late and three of them were
  waited for a delay line (64 ms) longer: 0.25 s per home on the printer, 1.56 s over the three `G28` of
  `hc_home.gcode` in MK404, now 0.13 s. The planner stops the motors between such a block and a shaped one
  (as it did for the hand-over to the stock interrupt), and the block waits for the pipeline to be empty.
  The travel of `G80` between probe points stays shaped. +120 B flash, no RAM.
  `homeaxis()` marks its own moves as well (`st_fts_set_homing()`): the homing calibration of the selftest calls it
  outside `G28`, and its moves away from the stop were still shaped there (on the printer Y counted one motor
  period short in 7 of 16 touches of that calibration, in none of 40 homes by `G28`). +26 B flash. Not covered
  by a simulator test: only the selftest reaches it.
- **Power panic:** the retract, the Z lift and the X park of the handler stay on this path, with every axis
  undelayed and unshaped (`fts_direct_all()`, until the reset that ends the handler). With the shaper delay
  the handler took 230 ms in MK404 instead of the 151 ms of the stock interrupt; undelayed it takes 168 ms
  (each move starts a few ms later, as the Z moves above). Whether the capacitors cover that has to be
  shown on the printer.
- **No stock interrupt:** with every block on this path the stock stepper interrupt is not built
  (`#ifndef FTS_STEPPER` in `stepper.cpp`: the interrupt, its trapezoid and end stop code and its state), and
  Timer1 belongs to this path from `st_init()` on. One thing goes with it: a move of X or Y with
  `enable_z_endstop()` on would not stop on the PINDA, which the X and Y step interrupts do not look at.
  Nothing on the MK3S plans such a move: the search for the calibration points of `M45` steps the motors
  by itself (`xyzcal.cpp`), and the callers in `mesh_bed_calibration.cpp` are compiled out by `NEW_XYZCAL`.
- **Cost** on the daily build (avr-gcc 15, `FW_SIZE_OPT=1`, release image): the homing and probing code
  takes about 0.8 KB flash, the power panic part about 0.1 KB, and leaving the stock interrupt out gives
  back about 4.6 KB (each measured on the tree of its own change, so they do not add up to the byte).
  Together, measured on one tree, 3,688 B flash less (249,970 B to 246,282 B, 7,670 B free) and 64 B RAM less (7,029 B
  to 6,965 B); deepest stack 749 B instead of 760 B (in the power panic test).
- **Time in interrupts** (cycles counted in the disassembly, 16 per us; the flush measured with Timer1 in
  MK404 over the 202 stops of a `G80` 7x7 with `G28 W`):
  - every X / Y step: at most 4 cycles more (the stall output is read and kept), at most 12 on a stalled step;
  - the X / Y step that stops the move: about 125 cycles (8 us) more, once per stop (`ev_stall_call`, its
    13 registers, `ev_hook_stall()`, `ev_halt()`);
  - every Z step, in the interrupts-off part of compare B that makes the step: 9 cycles more while no end
    stop is checked, at most 43 (2.7 us) while one is, at most 85 (5.3 us) on the step that stops;
  - the tick after a stop, in compare B with the motors standing: `fts_ev_flush()` with interrupts off, at
    most 62 us (the call a crash or a pause makes from `quickStop()`), then `fts_flush()` with interrupts
    on except for its own short part; both together at most 373 us.
- **Tests** (`--daily`, the daily build, against the stock firmware; until the stock interrupt left the FTS builds, against the same build with homing on it): all 44 touches and end positions
  of the checked homing on X and on Y at the phase and position they have on the stock interrupt; `G80` 7x7
  with the same mesh and the same X, Y and Z step counts; the stock profile print, the `M594 Z` passes with
  `G28 Z`, a crash, a power panic (in a line, in a curve of short moves, in the homing after a crash; its
  handler at most 25 ms slower), the 300 mm/s passes, and three `G28` with the reference
  build's steps in at most 0.5 s more (0.32 s measured against the stock firmware, 0.13 s against the same build while it could home on the stock interrupt). MK404's motor stalls at
  once at a stop, so this says nothing about how StallGuard behaves on the printer. Since the review of
  issue 254 these run as well, each on the daily build and on the stock firmware with the same result: a power panic 1.8 s into a mid-print
  `G28 X Y` and 7.7 s into a mid-print `G80` (the print recovers and ends where it should), the belt test of
  the menu (the selftest's axis length measurement), `G28 C` (the home phase calibration the selftest runs), a
  `G80` on a printer without its sheet (it fails, runs Z to the top, homes and levels again once the sheet is
  back), a Z stall while Z homes (Z stops within a step, the printer halts) and `M45` (four points found,
  same skew). The whole selftest is not run: MK404's filament sensor does not pass its sensor check.

## Continuous integration

`.github/workflows/sim-tests.yml` runs on every pull request (and on pushes to `MK3*`). Both jobs
call scripts in `ci/`, which also run locally:

- `ci/proto_tests.sh`: the core on the host (every path, all 7 shapers, exact step counts) and
  in simavr (MZV, the firmware's own step interrupts: the host model's steps at their times; CPU
  load table; 100 us pulses on the stall outputs between ticks all latched for crash detection, step 6).
- The firmware job builds stock, `FTS_STEPPER`, `FTS_STEPPER` with `FTS_HARMONICS` (farm mode off, which it needs to fit), the daily build, and a "lean" `FTS_STEPPER` build with `MMU_SUPPORT`,
  `FARM_MODE`, `CRASH_DUMP`, `MEMORY_DCODES` and `MEATPACK` off (built and size-checked only).
- `ci/sim_tests.py --stock <elf> --fts <elf> [--harm <elf>] [--daily <elf>] [--dailylang <elf>] --mk404 <MK404>` runs the MK404 runs in parallel (`--only <regex>` picks some), then checks:
  - flash size of every build;
  - FTS without shaper = stock (step counts, XY path within 1 step), FTS with MZV ends where
    stock ends, ringing at 57 / 40.4 Hz below 25 % of stock, pressure advance (M900 K);
  - `mk404/tests/stock_profile.gcode`, a 20 x 20 x 0.6 mm box sliced with the stock PrusaSlicer
    profiles (MK3S, 0.20mm SPEED, Prusament PLA: M862 checks, heating, G28 W, G80, intro line,
    M221 S95, M900 K0.05, 200 mm/s solid infill, retractions, end G-code), printed from the SD card
    with a blank EEPROM: every FTS build makes the X, Y and Z steps of stock (XY path within 1
    step; the daily build, which tunes its homing in that G28, compared from the end of the X/Y homing on) and exactly the E steps the G-code asks for (36,836; the stock build with LA 1.5 ends
    16 steps, 0.06 mm, ahead);
  - `mk404/tests/m960_settings.txt`: M960 on a blank EEPROM, M500 / M501, values out of range
    refused, a stored S0 kept over a reset, the Settings > Input shaping menu (type and X Hz)
    stored, M503; and a boot with garbage in the M960 EEPROM bytes: no shaper, and
    `print.gcode` makes the steps of stock;
  - SD card sorting: 34 entries (a folder, names sharing up to 40 characters, upper and lower
    case) in shuffled directory order; the 'Print from SD' menu must list them in order, by name
    and by time, on both builds. The list is identical, screen by screen, to the one of the
    firmware before the sort speed-ups (#35, #36);
  - checked X/Y homing (`stock_hchk*`, `fts_hchk*`, issue 206): stalls at different points of the electrical period, one
    period off and in mid-axis all end at the same home, a changed motor phase is learned; on 0.9 degree motors the homing
    threshold must be low enough that the motor doesn't end whole periods away from the stop (issue 239);
  - tuned X/Y homing (`daily_tune*`, `HOMING_AUTOTUNE`, issue 250), on 0.9 and 1.8 degree motors: a motor
    that slips above one threshold and stops early below another; the middle is found, tuned again when that
    value slips, home stays in place, and nothing is tuned after a crash;
  - crash detection on a stalled X motor (detected, recovered, final position right);
  - power panic in an SD print (saved position = motor position from the step trace, automatic
    recovery finishes the print);
  - fast power panic (`daily_ppcut*`, `FAST_POWER_PANIC`, issue 266): the power really goes off 10 or 60 ms after the
    warning, again during the recovery, or again while the next start copies the saved state; the print ends in the
    right place and at its height;
  - power panic, and a crash, on a curve of short moves: the print resumes from the move the
    motors were in, in its E frame;
  - every step trace (`motor`, issue 304): MK404's motors follow any steps, so the trace of each axis is given to a
    mass on a spring (70 Hz, damping 0.7, `vcd_tool.lag()`), and how far it falls behind says what the motor is
    asked to jump: a stop from 50 mm/s is 0.07 mm, a burst of n steps is n steps. At most `LAG_MAX` (X, Y 0.055 mm,
    Z 0.03, E 0.04) in every run, more only where a driver reports a stall or the power panic warning comes;
  - the chip's timing (`chip`, issue 304): three patches of MK404's simavr make an EEPROM write take 3.4 ms
    (`ci/simavr-eeprom-time.patch`), lose a serial character that the firmware does not read in time
    (`ci/simavr-uart-overrun.patch`: two wait in the receiver, a third in its shift register, the start bit of a
    fourth costs it) and report the longest stretches of 100 us or more with interrupts off, by the place where
    they start and how they end (`ci/simavr-irq-off.patch`). No run loses a character or lets one wait until the next would be lost, none
    touches the EEPROM during a write, and outside start-up, power panic and the stop or pause of a print interrupts are off for
    at most `IRQ_OFF_MAX` (150 us; M594 took 250 us before). `stock_uartover` shows that the simulator does lose
    characters: a line sent after `M112`;
  - at least `MIN_FREE` (200; 256 before issue 316) bytes of RAM never touched by the stack in any run.

  Printing from the SD card also exercises the card's CRC check (`SD_CHECK_AND_RETRY`): MK404
  sends a real CRC with every block. `mk404/run.sh` prints from a card when `SD=<8.3 name>` is set.
- MK404 is pinned to one commit and built with ten patches (`ci/mk404-heater-settemp.patch`, `-hotend-model`, `-sd-write` and `-powercut` are described below and in
  [simulator.md](../../docs/dev/simulator.md)). Its `--stack-watch` prints the
  lowest stack pointer seen (`lowest SP`) when it exits; `ci/mk404-stack.patch` makes it leave out the one or two
  instructions between the two halves of an SP write (`out SPH` ... `out SPL`), where SP is up to 256 B off. `ci/mk404-mscnt.patch` makes the
  TMC2130 model count MSCNT (register 0x6A) with every step, also against an end stop, as the chip
  does; MK404 reads it as 0 otherwise. It counts up on + moves of every axis, so in MK404 `M594`
  needs `R0` on Y where the printer needs `R1`. The same patch adds script actions for an end stop as on the printer:
  `X::AddStop(n)` (position in 1/256 full steps, one per touch) makes a motor held at the stop slip by whole electrical
  periods and MSCNT follow the DIR pin; `SetSlips(n)` lets it slip n periods before the
  stall shows, as on the printer; `ClearStops`, `SetMSCNT` and `PrintPos` go with it. `ci/simavr-masked-irq.patch` (applied
  to MK404's simavr) keeps a timer or external interrupt flag that is raised while its enable bit
  is off, and runs the interrupt once the bit is set again, as the chip does. Stock simavr drops
  it, so the soft PWM, temperature manager and power panic interrupts that the stepper
  masks for a moment were lost in MK404 (thermal model errors in a stock profile print, missed
  power panics). The harness in `avr/` uses the distribution's simavr unpatched. It masks Timer1
  compare B (re-armed 8 counts ahead, so a kept flag would only bring it forward by 4 us). The
  stale-flag path is covered only by the MK404 runs with the patch.

The stock profile prints start warm: `ci/mk404-heater-settemp.patch` adds the script action
`Heater_B::SetTemp` / `Heater_H::SetTemp`, which sets the bed (62 C) and nozzle (217 C) before
the firmware boots, so M190 and M109 return at once and the heater model goes on from there. They run
with the firmware's thermal model on: `ci/mk404-hotend-model.patch` adds `Heater_H::Model()`, a hotend
with the block (12.1 J/K, 38 W), the fan-dependent cooling and the 2.1 s sensor lag of the firmware's own
E3D V6 values, and the `heat` check wants no "TM: error" line in these prints (MK404's plain heater gave
about 250 in each, so the runs had the model off until issue 304). The
2.5 minutes of simulated heat-up from cold are tested on their own in `mk404/tests/warmup.gcode`
(stock, `FTS_STEPPER` + `FTS_HARMONICS`): heats to 215 / 60 C,
homes, no thermal error. A profile run takes about 95 s on 4 busy cores here and 140-190 s on a CI runner (the `ran` lines
of its log), a warm-up run about 85 s here and 177 s there; the whole `sim_tests.py` takes about 7 minutes on 4 cores. CI splits the runs into 5 parts on
separate runners (`--shard K/5 --run-only`, longest runs first, split by the times in `COST`),
and the `sim-firmware` job runs the checks on what they left (`--check-only`).

The results table lands in the job summary; the hex files and the simulator logs are
uploaded as the `sim-tests` artifact.

What it cannot show: anything about real motors, noise or resonance (the ringing number is a
model of a spring on the step trace), TMC chopper settings, or timing effects that simavr does
not model.

## Not done yet

- Stopping and saving a print (power panic, pause, crash, filament runout) keeps, for the blocks
  the generator is done with but the motors are not (20 to 40 ms of motion), what the resume
  needs (`fts_done[]` in stepper.cpp): the print resumes from the block the motors are in, as on
  stock. Only the last 8 such blocks are kept: with blocks shorter than about 4 ms the resume can
  start a few blocks late (a chord across them; with relative E, M83, their E is lost). `fts_freeze()` in the core, a hook for stopping
  at the end of the generated motion instead of at once, is not used.
- On the printer: a print with filament, and a power panic with a hot nozzle.
