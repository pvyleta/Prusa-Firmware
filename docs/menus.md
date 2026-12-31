---
title: Menus and settings
---

# Menus and settings

[Home](index.md)

Where every MK3.5ish setting is on the printer's LCD, what it does and how it is stored. The screens are
from the MK404 simulator running the 3.15.0 release build, which is the daily build in
[Build options](build-options.md) (`FTS_STEPPER`, `FTS_HARMONICS`, `ACCEL_ADXL345`, English, MMU off), with a fresh EEPROM. Only the
shaper frequencies were set first (`M960 T2 X52.4 Y41.8`, example values), so the pictures show a set-up
printer. On the printer the menus look the same, but your values will differ.

Items new in MK3.5ish are marked **new** below. Everything else is the stock Prusa 3.14 menu.

## Quick how-to

| I want to… | Where |
|---|---|
| Tell the firmware I have 0.9° motors | Settings > HW Setup > Custom steppers > X / Y / Z / E stepper |
| Change motor current or driver timing | Settings > HW Setup > Custom steppers > X / Y / Z / E chopper cfg |
| Change motor current during a print | Tune > Custom steppers > X / Y / Z / E chopper cfg |
| Turn input shaping on or off | Settings > Input shaping > Shaper |
| Choose the shaper and its frequencies | Settings > Input shaping > Type, X Hz, Y Hz |
| Measure the frequencies with an ADXL345 | Settings > Input shaping > Calibrate (both axes), Calibrate X, Calibrate Y |
| Turn the motor hum cancelling on or off | Settings > Input shaping > Tone cancel |
| Set linearity correction | Settings > Lin. correction |
| Switch Normal / Stealth mode | Settings > Mode (Tune > Mode during a print) |
| Turn crash detection on or off | Settings > Crash det. (Normal mode only) |
| Set pressure advance, junction deviation, print weight | G-code only, see [Settings without a menu](#settings-without-a-menu) |

## Where the menus are

The main menu opens with a click on the status screen. **Settings** is there when the printer is idle;
during a print, **Tune** takes its place.

<img src="img/menus/status.png" width="320" alt="Status screen">
<img src="img/menus/main-settings.png" width="320" alt="Main menu, Settings">
<img src="img/menus/main-printing-tune.png" width="320" alt="Main menu during a print, Tune">

The whole Settings menu in this build, from the top:

```
Settings
├── Temperature
├── Move axis                    (not while printing)
├── Disable steppers             (not while printing)
├── Fil. sensor
├── Fans check                   [On / Off]
├── Mode                         [Normal / Stealth]
├── Crash det.                   [On / Off]      (Normal mode only)
├── Input shaping              ← new  (FTS_STEPPER builds)
│   ├── Shaper                   [On / Off]
│   ├── Type                     [ZV / MZV / ZVD / EI / 2HUMP / 3HUMP]  (None only by M960 T0 or M502)
│   ├── X Hz                     0.0 - 200.0
│   ├── Y Hz                     0.0 - 200.0
│   ├── Tone cancel              [On / Off]  (FTS_HARMONICS builds)
│   ├── Calibrate                (ADXL345, not while printing)
│   ├── Calibrate X
│   └── Calibrate Y
├── HW Setup
│   ├── Steel sheets
│   ├── Nozzle d.
│   ├── Nozzle change
│   ├── Checks
│   ├── Fsensor Detection
│   └── Custom steppers        ← new
│       ├── X / Y / Z / E stepper   [Prusa / Moons / OMC]
│       └── X / Y / Z / E chopper cfg
│           └── toff, hstr, hend, tbl, sync, iRun, iHold
├── Mesh Bed Leveling
├── Lin. correction              (adds Algorithm ← new)
│   ├── Algorithm                [Default / Const tq]
│   └── X / Y / Z / E-correct
├── PINDA cal.                   [On / Off]
├── RPi port                     [On / Off]
├── Live adjust Z
├── SD card                      [Normal / FlashAir]
├── Sort                         [Time / Alphabet / None]
├── Sound                        [Loud / Once / Silent / Assist]
├── Brightness
└── HBed on load                 [Yes / No]
```

<img src="img/menus/settings-1.png" width="320" alt="Settings, top">
<img src="img/menus/settings-2.png" width="320" alt="Settings: Fil. sensor to Crash det.">
<img src="img/menus/settings-input-shaping.png" width="320" alt="Settings: Input shaping">
<img src="img/menus/settings-hw-setup.png" width="320" alt="Settings: HW Setup">
<img src="img/menus/settings-lin-correction.png" width="320" alt="Settings: Lin. correction">
<img src="img/menus/settings-4.png" width="320" alt="Settings, bottom">

## Settings > Input shaping (new)

Needs the new stepper (`FTS_STEPPER`; the release build has it). Every change is applied and stored in
the EEPROM, no `M500` needed: `X Hz` and `Y Hz` when you leave this menu, the others at once. More in [Input shaping](input-shaping.md).

<img src="img/menus/input-shaping-1.png" width="320" alt="Input shaping: Shaper, Type, X Hz">
<img src="img/menus/input-shaping-2.png" width="320" alt="Input shaping: Y Hz, Tone cancel">
<img src="img/menus/input-shaping-3.png" width="320" alt="Input shaping: Calibrate">

| Item | What it does | Values | Same as G-code |
|---|---|---|---|
| Shaper | Turns the shaping on or off. Print moves stay on the new stepper, and pressure advance works with both | On (default) / Off | `M960 S1` / `S0` |
| Type | The shaper. A click moves to the next one, from 3HUMP back to ZV | ZV, MZV, ZVD, EI, 2HUMP, 3HUMP. None (the default on a fresh EEPROM) only with `M960 T0` or `M502` | `M960 T1`…`T6` |
| X Hz, Y Hz | Resonance frequency per axis. 0 = no shaping on that axis; 0.1 to 4.9 is raised to 5 | 0.0 - 200.0 Hz, default 0 | `M960 X… Y…` |
| Tone cancel | Cancels the motors' hum at the speeds where it is loudest. Only in builds with `FTS_HARMONICS` | On (default in builds with `FTS_STEPPER`, such as the release build) / Off | `M594 E1` / `E0` |
| Calibrate | ADXL345 wizard: homes, lifts to 50 mm, measures X (sensor on the extruder), then Y (sensor on the bed), shows the MZV frequencies and stores them if you confirm. About 3 minutes | | `M957` |
| Calibrate X, Calibrate Y | The same for one axis; the other keeps its frequency | | `M957 X`, `M957 Y` |

The three Calibrate items need a build with `ACCEL_ADXL345` (the release build has it) and are hidden while
printing. Wiring the sensor and reading the results: [Input shaping](input-shaping.md).

## Settings > HW Setup > Custom steppers (new)

<img src="img/menus/hw-setup.png" width="320" alt="HW Setup: Custom steppers">
<img src="img/menus/custom-steppers-1.png" width="320" alt="Custom steppers: stepper types">
<img src="img/menus/custom-steppers-2.png" width="320" alt="Custom steppers: chopper cfg">

| Item | What it does | Values |
|---|---|---|
| X / Y / Z / E stepper | Motor type of that axis. A click moves to the next type, applies it and stores it. A 0.9° type runs X/Y/Z at 8 microsteps (E at 16), so steps/mm stay as stock. It also loads that type's default driver timing | Prusa (stock 1.8°, default), Moons (MS17HA2P4100), OMC (17HM15-0904S) |
| X / Y / Z / E chopper cfg | Driver timing and current of that axis, below | submenu |

Use the same motor type on X and Y. To go back to stock firmware, set all four to *Prusa* first: that clears
the custom driver timing from the EEPROM. More in [0.9° steppers and driver tuning](steppers.md).

### Chopper cfg

<img src="img/menus/chopper-1.png" width="320" alt="Chopper cfg: toff, hstr, hend">
<img src="img/menus/chopper-2.png" width="320" alt="Chopper cfg: tbl, sync, iRun, iHold">

Changes are applied and stored when you leave the submenu. The defaults depend on the stepper type.

| Item | What it is (TMC2130) | Range | Default 1.8° (Prusa) | Default 0.9° (Moons, OMC) |
|---|---|---|---|---|
| toff | Chopper off time | 0 - 15 | 3 | 2 |
| hstr | Hysteresis start | 0 - 7 | 5 | 2 |
| hend | Hysteresis end | 0 - 15 | 1 | 0 |
| tbl | Blanking time | 0 - 3 | 2 | 2 |
| sync | Chopper PWM sync | 0 - 7 | 0 | 0 |
| iRun | Run current | 1 - 31 | X 19, Y 24, Z 35, E 30 (`FTS_STEPPER=OFF` and the other printer variants: X 16, Y 20) | |
| iHold | Hold current | 0 - 31 | X 16, Y 20, Z 35, E 30 | |

Z runs at 35, which the menu shows as 31; it only changes when you turn the knob. Currents do not change
with the stepper type. Higher current gives more torque but makes crash detection less sensitive, see
[Crash detection tuning](crash-detection.md).

## Settings > Lin. correction

Stock menu with one new item, **Algorithm**: the stock wave or a constant-torque wave, for all four motors.
The correction values work as in stock (0 = off). More in [0.9° steppers and driver tuning](steppers.md).

<img src="img/menus/lin-correction-1.png" width="320" alt="Lin. correction: Algorithm">
<img src="img/menus/lin-correction-2.png" width="320" alt="Lin. correction: X to E">

## Tune > Cancel object (new, during a print)

Shown when the G-code labels its objects (`M486`, PrusaSlicer's Label objects: Firmware-specific, which
the MK3.5 print profiles use). One line per object, *Object [3 Print]*; a click switches it to *Skip*
(cancelled: its moves are left out from then on) and back. `FTS_STEPPER` builds.

## Tune > Custom steppers (new, during a print)

During a print, Tune > Custom steppers offers only **sync**, **iRun** and **iHold** per axis. They are
applied when you leave the submenu and stored. The stepper type and the chopper timing cannot change
mid-print. The rest of the Tune menu is stock (Speed, Nozzle, Bed, Fan speed, Flow, Change filament,
Fil. sensor, Fans check, Mode, Crash det., Sound, Brightness).

<img src="img/menus/tune-custom-steppers.png" width="320" alt="Tune: Custom steppers">
<img src="img/menus/tune-steppers.png" width="320" alt="Tune > Custom steppers">
<img src="img/menus/tune-chopper.png" width="320" alt="Tune > Custom steppers > X chopper cfg">

## Settings without a menu

These are set by G-code, usually from the slicer's start G-code. Details in the [G-code reference](gcode.md).

| Setting | G-code | Default | Stored |
|---|---|---|---|
| Pressure advance | `M900 K<k>`, same K as Linear Advance 1.5 | 0 (off) | No, the slicer sends it |
| Junction deviation | `M205 J<mm>`, 0 - 0.5; `J0` = stock jerk at corners | 0.013 | No |
| Max acceleration X / Y | `M201 X Y`, up to 4000 mm/s² | 1000 | `M500` |
| Max travel speed X / Y | `M203 X Y`, up to 300 mm/s | 200 | `M500` |
| Tone cancel values | `M594 X\|Y\|Z A B C D R`, speed band `F S H` | measured on 0.9° OMC motors; Z on the stock ones, below 14 mm/s | `M500` (not `F S H`) |
| Print weight on the bed | `M74 W<g>`, lowers the Y shaper frequency as the print gets heavier | 0 | No |
| Bed carriage mass | `M74 M<g>` or `M957 W<g>` | 1200 g | `M500` |
| Driver timing / current for a test | `TMC_SET_CHOP_<axis>`, `TMC_SET_CUR_<axis>`, `TMC_SET_WALG`, `TMC_SET_CRASH` | | No (RAM only) |

The [PrusaSlicer profile](prusaslicer.md) for this firmware sets pressure advance, acceleration and `M74`
for you.

`M502` resets the shaper, tone cancelling and bed mass to their defaults (then `M500` to store);
the stepper types and driver timing are reset by choosing *Prusa* in Custom steppers.

The screenshots are made with `prototype/input_shaping/mk404/lcd_shots.py`, which drives the knob in MK404
and saves the LCD; its header shows how to take them again after a menu changes.
