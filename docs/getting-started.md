---
title: Getting started
---

# Getting started

[Home](index.md)

## Which build

| Build | CMake options | For whom |
|---|---|---|
| Stock stepper | none | Only 0.9° motors and driver tuning. Closest to stock. |
| Input shaping | `-DFTS_STEPPER=ON` | Input shaping, pressure advance and exact step timing; homing and probing on the new stepper too. Pressure advance on the new stepper has only run in the simulator so far; power panic recovery passed on the printer only with `-DFAST_POWER_PANIC=ON` (as in the daily build), with a cold nozzle. |
| Full | `-DFTS_STEPPER=ON -DFTS_HARMONICS=ON -DFARM_MODE=OFF` | Adds `M594` tone cancelling. |

`ninja -C build MK3S_MULTILANG` builds all languages into `build/build_gen/MK3S/MK3S_MULTILANG.hex`.
All its texts, English too, come from the printer's external flash,
which PrusaSlicer's firmware updater writes along with the firmware. The printer checks at every start
that they belong to exactly this firmware. If it shows "No matching texts in external flash" (for example after
writing only the main chip with a hardware programmer), flash the MULTILANG file with PrusaSlicer, or use the
ENGLISH file. Until then nearly all texts are missing. The language that was set before stays set after an
update. The printer asks for the language only if it is not in the new firmware or damaged there, or
after the first update from a firmware that did not store it.
Details and what does not combine: [Build options and combinations](build-options.md).

The printer calls itself "Prusa i3 MK3.5ish" (status screen, `M115` `MACHINE_TYPE`). It still starts with
"Prusa i3 MK3", which custom G-code or host scripts may match. A blank EEPROM, stock firmware's "Prusa i3 MK3S"
and the names of earlier builds of this fork ("Prusa i3 MK3S 0.9", "Prusa i3 MK3S PRO") get the new name at the
next start; a name you set yourself is kept. With the release build
(`FTS_STEPPER`), use PrusaSlicer's Original Prusa MK3.5 printer profile with binary G-code turned off; the stock
MK3S profiles work too. Builds without `FTS_STEPPER` don't understand the MK3.5 G-code: use the MK3S profile there.

## Building

```
./utils/bootstrap.py          # fetches the toolchain (patched avr-gcc 15.3 on Linux)
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=cmake/AvrGcc.cmake [options from the table]
ninja -C build MK3S_ENGLISH
```

`CMAKE_BUILD_TYPE=Release` is needed: without it the firmware does not fit in flash. The hex file is
`build/build_gen/MK3S/MK3S_ENGLISH.hex`; flash it with PrusaSlicer's firmware updater as usual.

## After flashing

Where each of these settings is on the LCD, with screenshots: [Menus and settings](menus.md).

1. Pick your motors: Settings > HW Setup > Custom steppers. Selecting a stepper type sets its
   microsteps and chopper defaults and stores them; nothing else needs a rebuild.
2. If you built with `FTS_STEPPER`: set your resonance frequencies in Settings > Input shaping, or
   with `M960 T2 X<Hz> Y<Hz>` and `M500`. Without frequencies the new stepper runs with no shaper.
3. Your slicer's `M900 K` value means the same on the new stepper. Pressure advance on the
   new stepper has only run in the simulator so far, power panic recovery passed on the printer
   only with `FAST_POWER_PANIC` and a cold nozzle: `M900 K0` turns pressure advance off
   and `M960 S0` the shaping. To print on the stock stepper, build without `FTS_STEPPER`.

## Going back to stock firmware

Before flashing stock, set all four axes to *Prusa* in Custom steppers. That clears the custom chopper
settings from the EEPROM. Selecting *Prusa* is what clears them, so if you changed the chopper of an axis
that is already *Prusa*, click through the other types back to *Prusa*.
