---
title: Build options and combinations
---

# Build options and combinations

[Home](index.md)

## CMake options

| Option | Default | What it does |
|---|---|---|
| `FTS_STEPPER` | OFF | The new stepper: input shaping, pressure advance, every X / Y step at its exact time. Every move runs on it: homing and probing too (`G28`, `G80`, and the homing and Z moves of `M45` and of the selftest), stopped by the step that sees the end stop or the PINDA, and the moves of a power panic, without the shaper (issue #201). The stock stepper is not built. Einsy RAMBo with TMC2130 only. Sim-tested (`G28`, `G80`, crash, power panic, `M45`, belt test); on the printer (#201): homing, `G80`, a dry print, a crash, the selftest, `M45` and, with `FAST_POWER_PANIC` only, power cuts with a cold nozzle; not yet a power cut with a hot nozzle. |
| `FTS_HARMONICS` | OFF | `M594` tone cancelling (needs `FTS_STEPPER`) |
| `ACCEL_ADXL345` | OFF | `M955`: ADXL345 accelerometer on the P3 header; with `FTS_STEPPER` also `M957` input shaper calibration (MZV frequency per axis, issue #88) and `M74` (Y frequency follows the print's weight), about 7.3 KB flash and 360 B RAM. With `FTS_HARMONICS` it fits with `MMU_SUPPORT=OFF` and `FARM_MODE=OFF` (about 13.3 KB free at `FW_SIZE_OPT=1`) |
| `FW_SIZE_OPT` | 0 | 1 or 2: extra size optimisation flags |
| `FTS_EV_INLINE` | OFF | With `FTS_STEPPER`: the step time maths inline in the E and tone cancelling paths, about 90 cycles less per call and about 1.2 KB flash (issue #131). Fits with `MMU_SUPPORT=OFF` (the daily build) |
| `HOMING_AUTOTUNE` | OFF | X and Y home at 70 mm/s (0.9° motors: 62) instead of 50 (40 or 41.7), with a stall threshold the printer finds at its first home (issue #250), about 2.5 KB flash and 11 B RAM. See [Faster, self-tuning X/Y homing](steppers.md#faster-self-tuning-xy-homing). Tested on the printer with 0.9° motors and `FTS_STEPPER`, cold; with 1.8° motors in the simulator only. On the stock stepper it was sim-tested on MK3 before issue #201 removed that stepper from the `FTS_STEPPER` builds; CI now runs it only with `FTS_STEPPER`. Not tested: warm, and power panic recovery on the printer. On in the daily build |
| `PRINTF_SMALL` | OFF | The firmware's own small `printf` (`Firmware/printf_small.c`) instead of avr-libc's float `printf`: about 1.3 KB less flash. Knows the conversions the firmware uses (`%d %i %u %x %X %c %s %S %f %%`); `%f` rounds half up in float arithmetic, so a value at or within about half a float step below the middle between two steps (0.005 with `%.2f`) can print one unit of the last decimal higher (issue #235). On in the daily build |
| `XFLASH_DATA` | OFF | Diagnostic serial texts (M503, M310, calibration, autotune logs and the M957 report: about 3.6 KB) and the LCD font are stored in the external flash behind the language catalogs instead of in the firmware: about 3.2 KB less flash. Multi-language builds of printers with external flash only; needs `PRINTF_SMALL`. With no matching data in the external flash (only the main chip flashed) these lines are not printed and LCD symbols show as `?`. Texts a host needs (`ok`, temperatures, errors, M115, `//action:`) and everything printed in a fault stay built in (issue #235). On in the daily build |
| `HOTEND_FAN_FF` | OFF | Hotend heater power follows the print fan at once, instead of after the temperature has moved (issue #211), about 0.35 KB flash. Works only with a thermal model calibrated on the printer (`M310 A` or Calibration > Thermal Model cal.); calibrate again after putting a silicone sock on or taking it off. In the daily build |
| `FAST_POWER_PANIC` | OFF | At a power failure heaters, fans, X/Y/E motors and the backlight go off at once, and the state of the print is saved to the external flash within 4 ms on the printer (9 ms with the slowest flash chip), before the nozzle lifts; stock lifts first and then needs up to about 1 s for the EEPROM (issue #266). About 1.3 KB flash and 14 B RAM. Printers with external flash only. Tested on the printer with a cold nozzle. In the daily build |
| `JUNCTION_DEVIATION` (`Firmware/Configuration_adv.h`) | on | Junction deviation at joints instead of X/Y jerk, `M205 J` (issue #141), about 1.2 KB flash and 12 B RAM |
| `ARC_CHORD_ERROR` (`Firmware/Configuration_adv.h`) | on | G2/G3 pieces from a chord error limit (0.005 mm, longer up to 0.013 mm above ~140 pieces a second on FTS builds, 120 on stock), `M214 E` (issue #152), about 0.4 KB flash and 4 B RAM |
| `FARM_MODE`, `CRASH_DUMP`, `MEMORY_DCODES`, `MEATPACK` | ON | OFF compiles the stock feature out to save flash |
| `SKIP_LIVE_Z_NOTICE` | OFF | No first-layer-calibration notice at start-up (test builds) |
| `TEST_LOG` | OFF | Serial lines that only the tests read (test builds, on in the simulator tests): every slow touch of an X/Y home (`step= mscnt= pos=`), and with `FAST_POWER_PANIC` how long the save took and the power lasted (`UVLO record: ...`). About 0.25 KB flash |

## Combinations that make sense

Measured with avr-gcc 15.3 on 24 December 2026 (the daily build on 25 December 2026); the application area is 248 KB.

| Build | Flash free, English MK3S | All languages |
|---|---|---|
| none | about 22.0 KB | 31.7 KB |
| `FTS_STEPPER` | about 6.6 KB | 16.4 KB |
| `FTS_STEPPER` + `FTS_HARMONICS`, `FARM_MODE=OFF` | about 1.7 KB | 9.4 KB |
| `FTS_STEPPER` + `FTS_HARMONICS` + `ACCEL_ADXL345` + `FTS_EV_INLINE` + `HOTEND_FAN_FF` + `BGCODE` + `PRINTF_SMALL` + `XFLASH_DATA` + `HOMING_AUTOTUNE` + `FAST_POWER_PANIC`, `MMU_SUPPORT=OFF`, `FARM_MODE=OFF`, `FW_SIZE_OPT=1` (the daily build) | does not fit, 3.5 KB over (simulator only, `SIM_ENGLISH_256K`) | 5.8 KB |

A build with all languages is smaller than the English one: its texts are only in the external flash (2026-12, avr-gcc 15.3).

## Combinations that do not

- Any `FTS_` option without `FTS_STEPPER`.

## Runtime rules

- `M960 S0` turns off only the shaping. Print moves always run on the new stepper with `FTS_STEPPER`, so
  pressure advance (`M900 K`) and `M594` keep working. Stock Linear Advance is only in builds without it.
- `M594` needs 8 or 16 microsteps on X / Y; at 16 (stock 1.8° motors) only the 2nd harmonic (`C`, `D`).
- Stealth mode has no crash detection (as in stock).
- With `FTS_STEPPER` homing, mesh levelling and calibration run on the new stepper too, unshaped; the stock stepper is only in builds without it.
- `FTS_HARMONICS` replaces interrupt code, so it cannot be switched at runtime.
