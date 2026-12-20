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
| `ACCEL_ADXL345` | OFF | `M955`: ADXL345 accelerometer on the P3 header; with `FTS_STEPPER` also `M957` input shaper calibration (MZV frequency per axis, issue #88) and `M74` (Y frequency follows the print's weight), about 7.3 KB flash and 360 B RAM. With `FTS_EVENT` + `FTS_HARMONICS` it fits with `MMU_SUPPORT=OFF` and `FARM_MODE=OFF` (about 14.1 KB free at `FW_SIZE_OPT=1`) |
| `FW_SIZE_OPT` | 0 | 1 or 2: extra size optimisation flags |
| `JUNCTION_DEVIATION` (`Firmware/Configuration_adv.h`) | on | Junction deviation at joints instead of X/Y jerk, `M205 J` (issue #141), about 1.2 KB flash and 12 B RAM |
| `FARM_MODE`, `CRASH_DUMP`, `MEMORY_DCODES`, `MEATPACK` | ON | OFF compiles the stock feature out to save flash |
| `SKIP_LIVE_Z_NOTICE` | OFF | No first-layer-calibration notice at start-up (test builds) |

## Combinations that make sense

Measured with avr-gcc 15.3 on 20 December 2026, after junction deviation (#142, about 1.2 KB in every
build); the application area is 248 KB.

| Build | Flash free (English MK3S) |
|---|---|
| none | about 20.1 KB |
| `FTS_STEPPER` | about 6.6 KB |
| `FTS_STEPPER` + `FTS_EVENT` | about 1.2 KB |
| `FTS_STEPPER` + `FTS_FINE` + `FTS_HARMONICS` + `FW_SIZE_OPT=1` (does not fit without it) | about 6.3 KB |
| `FTS_STEPPER` + `FTS_EVENT` + `FTS_HARMONICS` + `FW_SIZE_OPT=1` | about 0.8 KB |
| same + `ACCEL_ADXL345`, `MMU_SUPPORT=OFF`, `FARM_MODE=OFF` (the daily build) | about 14.1 KB |

## Combinations that do not

- `FTS_FINE` with `FTS_EVENT`: the build refuses it. `FTS_EVENT` supersedes `FTS_FINE`.
- `FTS_HARMONICS` without `FTS_EVENT` or `FTS_FINE`: the 62.5 µs grid mixes with the step shifts and
  makes new tones at low speed. Only usable inside a speed band (`M594 … F S H`).
- Any `FTS_` option without `FTS_STEPPER`.
- Multi-language builds with `FTS_STEPPER`: they do not fit in flash.

## Runtime rules

- `M593 S0` sends print moves to the stock stepper: shaping, the new pressure advance and `M594` are then
  off, and `M900 K` is stock Linear Advance 1.5.
- `M594` needs 8 or 16 microsteps on X / Y; at 16 (stock 1.8° motors) only the 2nd harmonic (`C`, `D`).
- Stealth mode has no crash detection (as in stock).
- Homing, mesh levelling and calibration always use the stock stepper.
- `FTS_EVENT`, `FTS_FINE` and `FTS_HARMONICS` replace interrupt code, so they cannot be switched at runtime.
