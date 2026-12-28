---
title: Home
---

# MK3.5ish

MK3.5ish is a fork of [Prusa-Firmware](https://github.com/prusa3d/Prusa-Firmware) 3.14.1 for the Original Prusa
MK3S / MK3S+ with the Einsy RAMBo board. It started as 0.9° stepper support. By now it also has a new
stepper with input shaping, Klipper-style pressure advance, exact step timing and several ways to make
the motors quieter. Almost everything new is off by default or behind a build option; what a default build
does differently is in the tables below (junction deviation, for example, is on). The LCD menus look
like stock unless a feature adds an entry. Where each setting is on the LCD, with screenshots: [Menus and settings](menus.md).

**Download:** the latest MK3.5ish release (firmware hex) is on
[GitHub Releases](https://github.com/pvyleta/Prusa-Firmware/releases/latest). How to flash it and slice for it:
[Getting started](getting-started.md).

> **Status words used on these pages.** *On the printer*: run on a real MK3S. *Sim only*: built and
> tested in the simavr / MK404 simulators, never run on a printer. Nothing here is a Prusa release.

## Features

### Motors and drivers (every build)

| Feature | How to use it | Status |
|---|---|---|
| 0.9° stepper support per axis (Prusa / Moons / OMC) | Settings > HW Setup > Custom steppers | On the printer |
| Chopper timing per axis, stored | Custom steppers > X/Y/Z/E chopper | On the printer |
| Run / hold current per axis and chopper PWM sync, stored | Custom steppers; Tune during a print | On the printer |
| Linearity correction with stock or constant-torque wave | Settings > Lin. correction | On the printer |
| X/Y homing checks each touch, tries again on a mismatch and always lines up with the same motor phase | automatic, once the selftest has passed (restart after the first one) | On the printer (0.9° motors) |
| Faster X/Y homing (70 mm/s, 0.9° motors 62) with a stall threshold the printer finds itself | automatic at the first home, `HOMING_AUTOTUNE` (in the daily build); `M924 T` makes the next home tune again | On the printer (0.9° motors, cold); sim only with 1.8° motors |
| Crash detection tuning tools | `TMC_` G-codes | On the printer |

See [0.9° steppers and driver tuning](steppers.md) and [Crash detection tuning](crash-detection.md).

### Motion planning (every build)

| Feature | How to use it | Status |
|---|---|---|
| Junction deviation instead of X/Y jerk at joints: slicer curves keep their speed, sharp corners slow down | on by default, `M205 J` (`J0` = stock jerk) | Sim only |
| G2/G3 arcs cut into pieces at most 0.005 mm from the arc where the CPU keeps up (up to 0.013 mm on fast arcs; PrusaSlicer: 0.0125 mm): longer pieces on large arcs, so the printer keeps up at speed, shorter ones on small arcs | on by default, `M214 E` (`E0` = stock M214 rules: 1 mm pieces, shorter on small arcs) | Sim only |

### The new stepper (build option `FTS_STEPPER`)

| Feature | How to use it | Status |
|---|---|---|
| Input shaping: ZV, MZV, ZVD, EI, 2HUMP_EI, 3HUMP_EI | `M960`, Settings > Input shaping | On the printer (motion and sound tests, no print yet) |
| Pressure advance, same K as Linear Advance 1.5 | `M900 K`, Tune menu | Sim only |
| Power panic, pause and crash resume on the new stepper | automatic | On the printer: crash resume, and power panic with `FAST_POWER_PANIC` (in the daily build) and a cold nozzle; pause sim only |
| Exact step timing: every X / Y step from its own timer interrupt | with `FTS_STEPPER` | On the printer (motion and sound tests, no print yet) |
| Tone cancelling of the motors' torque ripple (`FTS_HARMONICS`) | `M594`, Settings > Input shaping | On the printer (Y axis) |

See [Input shaping](input-shaping.md), [Pressure advance](pressure-advance.md) and
[Quieter motors](quiet-motors.md).

### Size and housekeeping (every build)

- Faster SD card sorting that needs RAM only while you browse.
- About 3 KB of flash saved with identical behaviour (shared tables, merged strings), plus
  optional size flags and switches to compile out farm mode, crash dumps, memory D-codes and MeatPack.
- Built with a patched avr-gcc 15.3 on Linux and in CI.
- Every pull request runs the whole firmware in the MK404 simulator; see [How it is tested](testing.md).

## Pages

1. [Getting started](getting-started.md): which build to flash, and going back to stock
2. [Menus and settings](menus.md): where every setting is on the LCD, with screenshots
3. [0.9° steppers and driver tuning](steppers.md)
4. [Input shaping](input-shaping.md)
5. [Pressure advance on the new stepper](pressure-advance.md)
6. [Quieter motors](quiet-motors.md)
7. [Crash detection tuning](crash-detection.md)
8. [Build options and combinations](build-options.md)
9. [G-code reference](gcode.md) for the commands this fork adds
10. [How it is tested](testing.md)
11. [PrusaSlicer profile](prusaslicer.md) for this firmware
12. [Several printers on one Raspberry Pi](prusalink.md) with PrusaLink and Prusa Connect

## Credits

0.9° stepper support builds on work by [Clixster](https://github.com/Clixster/Prusa-Firmware/tree/MK3_3.11.0_CLX)
and [Guykuo](https://github.com/guykuo/Prusa-Firmware/tree/0.9-Degree-Stepper-Support). The shapers and the
pressure advance follow [Klipper](https://www.klipper3d.org/). The firmware is GPL 3, like Prusa-Firmware.
