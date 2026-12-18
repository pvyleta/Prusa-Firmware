# Input shaping for the 8-bit MK3S: fixed-time-slice stepper prototype

This directory is a self-contained prototype. It does not change the firmware build.

## The idea

The stock stepper interrupt is event driven: every interrupt is one step of the fastest axis,
and the interrupt itself works out the trapezoid, the timer value and linear advance. An input
shaper has to add delayed copies of the motion, which does not fit that structure. Marlin's AVR
shaper solves it by remembering the time of every single step for the length of the delay,
which is why it is RAM hungry, limited to ZV and slows the step rate.

This prototype turns the stepper around into three small stages:

1. **Generator** (once per millisecond): turns the planner's trapezoid blocks into the exact
   number of steps each axis makes in this millisecond. Step counts are exact, nothing is
   rounded away.
2. **Shaper** (once per millisecond): a delay line of those per-millisecond step counts, one
   byte per axis and millisecond. Any shaper is a handful of taps into that delay line, each
   one multiply and add. The tap weights sum to exactly 256, so the output contains exactly
   the same number of steps as the input. X and Y get their own shaper; Z and E get a plain
   delay equal to the shapers' centre, so all four axes stay in step.
3. **Step interrupt** (16 kHz while moving, 1 kHz while idle): a tiny fixed-rate DDA that
   spreads the shaped step count of the current millisecond evenly over 16 slots. It carries
   the sub-step phase across milliseconds and through direction changes, so it never gains
   or loses a step.

Because the shaper works on step counts per millisecond and not on individual steps, its cost
does not depend on the step rate, and a stronger shaper only costs a few more taps:

| Shaper | taps per axis |
| --- | --- |
| ZV | 3 |
| MZV, ZVD, EI | 5 |
| 2HUMP_EI | 7 |
| 3HUMP_EI | 9 |

## Files

- `fts_core.[ch]`: the core (generator, delay lines and taps, segment queue, DDA). Plain C,
  the same source is used on the host and on the AVR.
- `fts_shapers.[ch]`: shaper definitions (same pulse definitions as Klipper) to integer taps.
- `host/`: block generator that mimics `planner.cpp`, host harness, analysis scripts.
- `avr/main.c`: ATmega2560 harness with the Timer1 wiring the firmware would use.
- `avr/simrun.c`: simavr runner. Logs every step edge and times the interrupts exactly.
- `avr/stock_ref/`: harness around the *unmodified stock stepper interrupt*, cut out of
  `Firmware/stepper.cpp` at build time, as the reference for CPU load and for the path.

## Running it

Needs `gcc`, `python3` with numpy and scipy, `avr-gcc`, `libsimavr-dev` and `libelf-dev`.

```
make                 # host harnesses for the test paths ring, ringxy, square, circle, fast
make report          # shaper quality tables
./run_avr.sh circle 2 57 2 40.4     # AVR run: MZV on X at 57 Hz and on Y at 40.4 Hz
make out/stock_circle.elf && ./out/simrun out/stock_circle.elf out/stock_circle.csv
./out/sim_circle 2 57 2 40.4 out/circle_host.csv
python3 host/compare_traces.py out/circle_host.csv out/avr_circle.csv
```

Shaper numbers: 0 none, 1 ZV, 2 MZV, 3 ZVD, 4 EI, 5 2HUMP_EI, 6 3HUMP_EI.

## Results (ATmega2560 at 16 MHz in simavr, avr-gcc 7.3 -Os -flto)

CPU time taken by the stepper, interrupt entry to return:

| Test path | Stock interrupt, no shaping | This core, MZV on X and Y |
| --- | --- | --- |
| ring: 60 mm on X at 150 mm/s (15 kHz) | 32 % mean, 36 % worst 10 ms | 23 %, 24 % |
| square: 40 mm perimeters at 100 mm/s with E | 33 %, 39 % | 26 %, 27 % |
| circle: 0.5 mm segments at 80 mm/s, X Y Z E | 26 %, 38 % | 31 %, 33 % |
| fast: 200 mm travels at 300 mm/s (30 kHz) | 42 %, 54 % | 25 %, 27 % |
| fast at 200 steps/mm (60 kHz) | not possible, capped at 40 kHz | 26 %, 28 % |

The stock numbers are without linear advance activity and without endstop checks, so they are
a lower bound. Shaping itself is 2 to 3 points of the new core's load (circle: 28.6 % without
a shaper, 30.5 % with MZV, 31.7 % with 3HUMP_EI on both axes).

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

## Not done yet

Everything that makes it a firmware feature rather than a core: wiring into `stepper.cpp`,
linear advance in the generator, endstops and homing (shaper bypassed), crash detection, power
panic, pause and resume, `st_synchronize`, G-code and EEPROM for the shaper settings, and tests
on a real printer. The step interrupt runs on a fixed 62.5 us grid, so step timing has up to
+-31 us of jitter; that is the same order as the stock firmware's double and quad stepping
above 10 kHz, but how it sounds on the TMC2130 has to be heard on hardware.
