---
title: G-code reference
---

# G-code reference

[Home](index.md)

Commands this fork adds or extends. "RAM" means until the next restart, without writing the EEPROM; the
menu stores the same settings.

## The new stepper (`FTS_STEPPER` builds)

| G-code | Parameters | Notes |
|---|---|---|
| `M593` | `S0\|1` stock / new stepper for print moves; `T` shaper 0 none, 1 ZV, 2 MZV, 3 ZVD, 4 EI, 5 2HUMP_EI, 6 3HUMP_EI; `X`, `Y` frequency in Hz, 0 or 5-500 | No parameters: report. `M500` stores, `M501` loads, `M502` resets. |
| `M900` | `K` | Pressure advance on the new stepper, Linear Advance 1.5 on the stock one |
| `M594` | `X\|Y`, `A` / `B` 1st harmonic amplitude (1/1000 step) / phase (°), `C` / `D` 2nd harmonic, `R1` angle falls with position, `F` `S` `H` speed band in mm/s | `FTS_HARMONICS` builds, RAM, 8 microsteps only, resend after homing |
| `M955` | | `ACCEL_ADXL345` builds. Checks the ADXL345 on P3 (MMU row: pin 1 5 V, 3 SCL, 5 SDA, 7 GND): prints one sample in 1/256 g (Z about 256 lying flat) and the result (0 OK, 1 MMU UART on: after the MMU has been used, turn it off and reboot, 2 no answer, 3 wrong device ID). |
| `M956` | `X` or `Y`, `A` excitation in mm/s² per Hz, 10-200 (default 75, as Klipper) | `ACCEL_ADXL345` + `FTS_STEPPER` builds. Resonance sweep of one homed axis, 5-135 Hz in 1 Hz steps (about 1 min): shakes the axis with a sine (up to ~0.4 mm at 5 Hz, back exactly where it started), prints the sensor's response at each frequency in mm/s² and the best frequency of every shaper type (Klipper's method). A shaper that is set is off during the sweep. Put the sensor on the part that moves. |
| `M957` | | `ACCEL_ADXL345` + `FTS_STEPPER` builds, also Settings > Input shaper > Calibrate. LCD wizard: homes X/Y, moves to the bed centre, measures X (sensor on the extruder), then Y (sensor on the bed), picks one shaper type and a frequency per axis with Klipper's method and saves them if you confirm (same EEPROM settings as M593 + M500). About 3 min. |

## Motor drivers

| G-code | Parameters | Notes |
|---|---|---|
| `TMC_SET_CHOP_<axis>` | `toff hstr hend tbl [sync]` | RAM |
| `TMC_SET_CUR_<axis>` | `run [hold]`, driver units: run 1-31, hold 0-31 | RAM, out-of-range refused |
| `TMC_SET_WALG` | `0` stock, `1` constant torque, `254` stored one | RAM, wave algorithm for the next `TMC_SET_WAVE_` |
| `TMC_SET_WAVE_<axis>` | linearity value | RAM (stock command) |
| `TMC_SET_CRASH` | `0\|1` | RAM, crash detection off / on; without a value only reports |
| `TMC_SET_SGT_<axis>` | stallGuard threshold, negative allowed | RAM |
| `TMC_SG_START_<axis>`, `TMC_SG_STOP` | | stallGuard read-out |
| `M914` / `M915` | `P` store, `R` back to stored | Normal / stealth mode (stock) |
| `M907` | `X Y Z E` in mA | Run and hold current to the same value (stock) |
| `M913` | | Prints the motor currents (stock) |

Stepper types can only be changed in the menu: they change microsteps, steps/mm and chopper defaults
together. For a RAM-only test, `M350` and `M92` change microsteps and steps/mm.
