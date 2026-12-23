---
title: Build options and combinations
---

# Build options and combinations

[Home](index.md)

## CMake options

| Option | Default | What it does |
|---|---|---|
| `FTS_STEPPER` | OFF | The new stepper: input shaping, pressure advance |
| `FTS_EVENT` | OFF | Every X / Y step at its exact time (needs `FTS_STEPPER`) |
| `FTS_FINE` | OFF | Older exact timing on top of the grid, below 8 kHz (needs `FTS_STEPPER`; not with `FTS_EVENT`) |
| `FTS_HARMONICS` | OFF | `M594` tone cancelling (needs `FTS_STEPPER`) |
| `ACCEL_ADXL345` | OFF | `M955`: ADXL345 accelerometer on the P3 header; with `FTS_STEPPER` also `M957` input shaper calibration (MZV frequency per axis, issue #88) and `M74` (Y frequency follows the print's weight), about 7.3 KB flash and 360 B RAM. With `FTS_EVENT` + `FTS_HARMONICS` it fits with `MMU_SUPPORT=OFF` and `FARM_MODE=OFF` (about 11.4 KB free at `FW_SIZE_OPT=1`) |
| `FW_SIZE_OPT` | 0 | 1 or 2: extra size optimisation flags |
| `FTS_EV_INLINE` | OFF | With `FTS_EVENT`: the step time maths inline in the E and tone cancelling paths, about 90 cycles less per call and about 1.2 KB flash (issue #131). Fits with `MMU_SUPPORT=OFF` (the daily build) |
| `JUNCTION_DEVIATION` (`Firmware/Configuration_adv.h`) | on | Junction deviation at joints instead of X/Y jerk, `M205 J` (issue #141), about 1.2 KB flash and 12 B RAM |
| `ARC_CHORD_ERROR` (`Firmware/Configuration_adv.h`) | on | G2/G3 pieces from a chord error limit (0.005 mm, longer up to 0.013 mm above ~140 pieces a second on FTS builds, 120 on stock), `M214 E` (issue #152), about 0.4 KB flash and 4 B RAM |
| `FARM_MODE`, `CRASH_DUMP`, `MEMORY_DCODES`, `MEATPACK` | ON | OFF compiles the stock feature out to save flash |
| `SKIP_LIVE_Z_NOTICE` | OFF | No first-layer-calibration notice at start-up (test builds) |

## Combinations that make sense

Measured with avr-gcc 15.3 on 20 December 2026, after junction deviation (#142, about 1.2 KB in every
build) and the planner speed-ups of #131 (fast square root, about 0.7 KB in every build, more with
`FTS_STEPPER`); the application area is 248 KB.

| Build | Flash free (English MK3S) |
|---|---|
| none | about 19.2 KB |
| `FTS_STEPPER` | about 5.5 KB |
| `FTS_STEPPER` + `FTS_EVENT` + `FW_SIZE_OPT=1` (does not fit without it) | about 6.9 KB |
| `FTS_STEPPER` + `FTS_FINE` + `FTS_HARMONICS` + `FW_SIZE_OPT=1` (does not fit without it) | about 5.4 KB |
| `FTS_STEPPER` + `FTS_EVENT` + `FTS_HARMONICS` + `FW_SIZE_OPT=2` (does not fit with 1) | about 0.5 KB |
| `FTS_STEPPER` + `FTS_EVENT` + `FTS_HARMONICS` + `ACCEL_ADXL345` + `FTS_EV_INLINE`, `MMU_SUPPORT=OFF`, `FARM_MODE=OFF`, `FW_SIZE_OPT=1` (the daily build) | about 11.4 KB |

## Combinations that do not

- `FTS_FINE` with `FTS_EVENT`: the build refuses it. `FTS_EVENT` supersedes `FTS_FINE`.
- `FTS_HARMONICS` without `FTS_EVENT` or `FTS_FINE`: the 62.5 µs grid mixes with the step shifts and
  makes new tones at low speed. Only usable inside a speed band (`M594 … F S H`).
- Any `FTS_` option without `FTS_STEPPER`.
- All languages (`MK3S_MULTILANG`) with `FTS_STEPPER`, `FTS_EVENT`, `FTS_HARMONICS` and the MMU: 3.3 KB too big.
  A multi-language build is 2.2 to 2.7 KB bigger than the English one. Free in the other builds (2026-12): stock stepper 17.2 KB,
  `FTS_STEPPER` 1.5 KB, with `FTS_EVENT` 3.3 KB, with `FTS_FINE` and `FTS_HARMONICS` 1.9 KB, daily build 8.3 KB.

## Runtime rules

- `M960 S0` turns off only the shaping. Print moves always run on the new stepper with `FTS_STEPPER`, so
  pressure advance (`M900 K`) and `M594` keep working. Stock Linear Advance is only in builds without it.
- `M594` needs 8 or 16 microsteps on X / Y; at 16 (stock 1.8° motors) only the 2nd harmonic (`C`, `D`).
- Stealth mode has no crash detection (as in stock).
- Homing, mesh levelling and calibration always use the stock stepper.
- `FTS_EVENT`, `FTS_FINE` and `FTS_HARMONICS` replace interrupt code, so they cannot be switched at runtime.
