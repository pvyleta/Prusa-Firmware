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
| `M960` | `S0\|1` shaping off / on (pressure advance works with both); `T` shaper 0 none, 1 ZV, 2 MZV, 3 ZVD, 4 EI, 5 2HUMP_EI, 6 3HUMP_EI; `X`, `Y` frequency in Hz, 0 or 5-500 | No parameters: report. `M500` stores, `M501` loads, `M502` resets. Was `M593` up to and including 3.15.0. `M593` (Marlin 2 / Buddy syntax, such as the stock MK3.5 end G-code's `M593 X T2 F0`) is accepted and ignored, so sliced G-code never changes the shaper. |
| `M900` | `K` | Pressure advance (0-10, same K as Linear Advance 1.5, more than 1 works like 1; Linear Advance 1.0 values such as `K30` are refused). Builds without `FTS_STEPPER`: stock Linear Advance |
| `M572` | `S` pressure advance in s; `W` smooth time in s, 0-0.04 (default 0.04) | Same as `M900 K` (Klipper / Prusa Buddy syntax, same unit), so PrusaSlicer's MK3.5 filament profiles set it. The E speed is averaged with a triangle `W` wide, as in Buddy. `W` is RAM only. No parameters: report. |
| `M486` | `T` reset, `S` current object (-1: not an object), `P` cancel, `U` un-cancel, `C` cancel current, `A` name (ignored) | Object cancel as in Prusa's Buddy firmware: moves of a cancelled object are skipped. PrusaSlicer writes the labels with Label objects: Firmware-specific (the MK3.5 print profiles do). Tune > Cancel object lists the objects. Reset when an SD print starts or ends, a print is stopped, all motors are turned off (`M84`/`M18` without axes or `S`, not while paused: end G-code, host cancel scripts), or a new file's object list starts (PrusaSlicer's first `M486 A` name, for object 0). A pause or crash keeps the cancelled objects; recovery after a power failure forgets them (the rest of the print prints every object). |
| `M555` | `X Y` front left corner, `W H` size, mm | Print area, from Prusa's stock MK3.5 printer profile. While a print runs, the next plain `G28` after it homes without leveling the whole bed (`G29` follows); later ones level as usual. Forgotten after `G29 A` and when a print starts or ends. |
| `G29` | `P1` [`X Y W H`] level an area, `P3.x` (accepted, no-op), `A` activate | MK3.5 mesh bed leveling as the stock MK3.5 start G-code sends it: `G29 P1` collects the `M555` print area (or the area given), `G29 A` runs one `G80` over all of them; without an area the whole bed. |
| `M594` | `E0\|1` off / on; `X\|Y\|Z`, `A` / `B` 1st harmonic amplitude (1/1000 of 1/32 electrical period: a step at 8 microsteps) / phase (°), `C` / `D` 2nd harmonic, `R1` angle falls with position, `F` `S` `H` speed band in mm/s (default: every speed on X and Y, below 14 on Z = `H14`; `H0` = no limit) | `FTS_HARMONICS` builds, 8 or 16 microsteps; at 16 no `A` / `B` and `C` up to 240. Setting an axis turns it on. `M500` stores all but `F S H`, `M501` loads, `M502` resets; Settings > Input shaping > Tone cancel |
| `M955` | | `ACCEL_ADXL345` builds. Checks the ADXL345 on P3 (MMU row: pin 1 5 V, 3 SCL, 5 SDA, 7 GND): prints one sample in 1/256 g (Z about 256 lying flat) and the result (0 OK, 1 MMU UART on: after the MMU has been used, turn it off and reboot, 2 no answer, 3 wrong device ID). |
| `M957` | | `ACCEL_ADXL345` + `FTS_STEPPER` builds, also Settings > Input shaper > Calibrate. LCD wizard: homes (Z too if not homed yet), lifts the nozzle to 50 mm, moves to the bed centre, measures X (sensor on the extruder), then Y (sensor on the bed; it may be unplugged and plugged in again in between, and a sensor not found can be tried again), picks the MZV frequency per axis with Klipper's method (MZV is Prusa's default on every printer), flags results outside 35-70 Hz, and saves them if you confirm (same EEPROM settings as M960 + M500). About 3 min. `M957 X` or `M957 Y` (menu: Calibrate X / Calibrate Y) measures one axis; the other keeps its frequency. `M957 W<g>`: Y only, with a known weight (best 1 kg or more) on the bed, after a normal calibration; measures the bed carriage's mass for `M74` and saves it if you confirm. |
| `M74` | `W` grams printed on the bed, `M` bed carriage mass in g | `ACCEL_ADXL345` + `FTS_STEPPER` builds. Lowers the Y shaper frequency as the print gets heavier: f = f0 √(M / (M + W)), like Prusa's MK4 firmware (which uses a straight line). Changes the Y shaper without a stop, once Y has moved 0.5 Hz: the new shaper takes over the next time Y stands still for a shaper length (about 20 ms, as at the layer change), so it never changes the motion of a printed line; until then the old one stays. Homing (G28) sets W back to 0, so a profile without `M74` prints with the calibrated frequency. In PrusaSlicer: Printer > Custom G-code > After layer change: `{if ! spiral_vase}M74 W[extruded_weight_total]{endif}`, and `M74 W0` in the start G-code. `W` is RAM only; `M500` stores `M` (default 1200 g, an estimate of the moving bed). No parameters: report. |

G-code sliced with Prusa's stock MK3.5 printer profile also passes the checks at its start: `M862.3`
accepts "MK3", "MK3S" and "MK3.5" (not with the MMU on), the G-code level is 2 (`M862.5 P2`), and
`M115 U` with a version of 4 or more (Buddy firmware) asks for no upgrade. Binary G-code (`.bgcode`)
needs a build with `BGCODE`, such as the release build: picking such a file in the SD menu offers to convert it first; the G-code
then replaces the `.bgcode` on the card (one without checksums is kept).
Other builds only show a message; untick Printer Settings > General > Supports binary G-code for them.

## Motor drivers

| G-code | Parameters | Notes |
|---|---|---|
| `TMC_SET_CHOP_<axis>` | `toff hstr hend tbl [sync]` | RAM |
| `TMC_SET_CUR_<axis>` | `run [hold]`, driver units: run 1-31, hold 0-31 | RAM, out-of-range refused |
| `TMC_SET_WALG` | `0` stock, `1` constant torque, `254` stored one | RAM, wave algorithm for the next `TMC_SET_WAVE_` |
| `TMC_SET_WAVE_<axis>` | linearity value | RAM (stock command) |
| `TMC_SET_CRASH` | `0\|1` | RAM, crash detection off / on; recovering or cancelling a print after a crash goes back to the menu setting; without a value only reports |
| `TMC_SET_SGT_<axis>` | stallGuard threshold, negative allowed | RAM |
| `TMC_SG_START_<axis>`, `TMC_SG_STOP` | | stallGuard read-out |
| `M914` / `M915` | `P` store, `R` back to stored | Normal / stealth mode (stock) |
| `M907` | `X Y Z E` in mA | Run and hold current to the same value (stock) |
| `M913` | | Prints the motor currents (stock) |

Stepper types can only be changed in the menu: they change microsteps, steps/mm and chopper defaults
together. For a RAM-only test, `M350` and `M92` change microsteps and steps/mm.

## Motion (every build)

| G-code | Parameters | Notes |
|---|---|---|
| `M205` | `J` junction deviation in mm, 0-0.5; `J0` off | RAM, default 0.013 (`JUNCTION_DEVIATION_MM`), which `M502` brings back. The speed at the joint of two moves follows from the acceleration and the deviation (Grbl, Marlin 2, Klipper), capped on curves of short moves at √(acceleration × radius). It replaces the X/Y jerk at joints; Z and E jerk and the jerk for starts and stops stay. `J0`: stock X/Y jerk at joints. `M503` reports it. |
