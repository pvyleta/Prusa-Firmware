---
title: PrusaSlicer profile
---

# PrusaSlicer printer profile

**Recommended:** pick PrusaSlicer's stock *Original Prusa MK3.5* printer and untick *Printer Settings > General >
Supports binary G-code*. Prusa's MK3.5 print and filament profiles then work as they are (release build,
`FTS_STEPPER`). The bundle described below is optional and is not part of the releases.

The firmware prints G-code from the stock *Original Prusa i3 MK3S & MK3S+* profile as before. The
fork's own printer profile is based on Prusa's **MK3.5** instead: the MK3.5 is the same frame, extruder
and hotend as the MK3S+ with a 32-bit board and input shaping, so its print and filament profiles fit a
MK3S running this firmware's input shaper better than the MK3 ones.

- **Printer model MK3.5.** PrusaSlicer then offers Prusa's MK3.5 print profiles (*0.20mm SPEED @MK3.5 0.4*,
  *0.20mm STRUCTURAL @MK3.5 0.4*, *0.15mm SPEED*, *0.10mm FAST DETAIL*, and the ones for other nozzles)
  and its MK3.5 filament profiles (for example *Generic PLA @MK3.5* at 220 °C, 230 °C on the first layer,
  where the MK3 profile prints at 215 °C). The MK3 profiles no longer show for this printer. The start
  G-code still checks for an MK3S (`M862.3 P "MK3S"`), which is what the firmware reports.
- **Start and end G-code** are this fork's MK3S ones (`G80` mesh levelling, intro line, extruder current
  by print profile), not the MK3.5's. The output stays plain text G-code (no binary G-code) with PNG
  thumbnails.
- **Machine limits as on the MK3.5:** 4,000 mm/s² for X, Y, extruding and travel moves, 300 mm/s for X
  and Y, 2,500 mm/s² for E. Z is the exception: 16 mm/s instead of the MK3.5's 12, the speed at which Z is quietest
  (silent mode stays at 12). Like the MK3.5 profile, every layer change lowers X and Y from 4,000 to
  2,500 mm/s² as the print gets heavier (`M201`, by printed weight up to 1.4 kg). The firmware accepts
  more than 2,500 mm/s² and 200 mm/s only in `FTS_STEPPER` builds (up to 4,000 and 300, see
  [Input shaping](input-shaping.md)); other builds cap X and Y at 2,500 and 200, as stock does. Silent
  mode keeps the stock 960 mm/s² and 100 mm/s. Maximum junction deviation 0.013 mm, the firmware's default
  (`M205 J`, issue #141): PrusaSlicer 2.9.4 and later then estimate print time (and the `M73` remaining
  time the printer shows) with junction deviation instead of jerk. With the *Marlin (legacy)* G-code
  flavour PrusaSlicer does not write `M205 J`, so the firmware keeps its own value.
- **Pressure advance from the MK3.5 values.** The filament profiles send `M572 S` (Klipper / Buddy syntax,
  for example PLA 0.035, PETG 0.052 with a 0.4 mm nozzle) instead of `M900 K`. `FTS_STEPPER` builds take
  `M572 S` as `M900 K`, in the same unit (s). Other builds answer `Unknown command` and print without
  pressure advance: use the stock profile with them.
- **Object cancel (`M486`).** The MK3.5 print profiles label objects for the firmware. `FTS_STEPPER`
  builds can cancel an object during the print: Tune > Cancel object, or `M486 P<index>` over USB.
- **Bed weight for the Y shaper (`M74`).** After every layer the slicer tells the printer how many grams
  are on the bed, so the Y shaper frequency follows the heavier bed: After layer change G-code
  `{if ! spiral_vase}M74 W[extruded_weight_total]{endif}` (the same line as Prusa's MK3.5 and MK4
  profiles), and `M74 W0` in the start G-code. `M74` needs a build with `ACCEL_ADXL345` and
  `FTS_STEPPER`; other builds answer `Unknown command` and print on.
- **Retraction as on the MK3.5:** 0.2 mm Z lift (0.4 on the MK3), 1.5 mm minimum travel before a retract.
- **Printers for 0.25, 0.6 and 0.8 mm nozzles**, *Original Prusa i3 MK3.5ish 0.25 nozzle* and so on, with
  the MK3.5's nozzle settings. The MK3.5's 0.3 and 0.5 mm nozzles have no printer here. The firmware's
  nozzle setting (*HW Setup > Nozzle d.*, checked by `M862.1`) offers 0.2, 0.25, 0.3, 0.4, 0.5, 0.6 and 0.8.
- **Print profiles *0.20mm SPEED @MK3.5ish 0.4*** and so on, for the 0.25, 0.4, 0.6 and 0.8 mm nozzles: Prusa's
  MK3.5 profiles of the same names (`PrusaResearch` 2.5.20) with one change, `travel_speed_z` 16 instead of 12. The
  slicer takes the Z travel speed from the print profile, so with Prusa's own *@MK3.5* profiles, which also show for
  this printer, Z moves at 12 mm/s. Not yet checked in PrusaSlicer or in a print.
- **Filament profiles *Generic PETG @MK3.5ish* and *Prusament PETG @MK3.5ish*** (0.4 mm nozzle, shown
  only for this printer): Prusa's profiles with the flow limit raised from 8 to 12 mm³/s. Temperatures
  and everything else stay stock (Generic 240 °C, Prusament 250 °C, as on the MK3.5). Not yet checked in
  a print.

  Flow tests on the owner's printer (stock V6, brass 0.4 mm nozzle, Prusament PETG at 240 °C and PLA at
  215 °C, bed off, 150 mm or 20 s of filament per step extruded into the air, nozzle temperature logged
  every second): with both filaments the extruder first clicked at 20 mm³/s (PETG ran 16 without a click). The heater block
  dipped only 2 to 3 °C and recovered within about 15 s, with the heater at most about 75 % (PETG) and
  55 % (PLA) on, so the limit is how fast the hotend melts the plastic, not the heater. 12 mm³/s for PETG
  leaves room for the back pressure of a real print.

The profile has `PRINTER_FIRMWARE_MK35ISH` in its printer notes for print or filament profiles that
should only show up with this firmware. Input shaper and tone cancelling settings are not in the profile:
they are stored in the printer (`M960`, `M594` and `M500`).

## Without the bundle: Prusa's stock MK3 or MK3.5 printer

`FTS_STEPPER` builds also print G-code sliced for Prusa's own *Original Prusa MK3S* or *Original Prusa
MK3.5* printer, for example from someone who brings an SD card to a shared printer. The MK3.5 start
G-code's checks pass (`M862.3 P "MK3.5"`, `M862.5 P2`, `M115 U8...` asks for no upgrade), `M555` and
`G29` level the print area with `G80`, and its end G-code's `M593 X T2 F0` leaves the stored shaper alone.
What you lose against the bundle: the MK3.5 start G-code skips the fork's intro line and the extruder
current per print profile.

PrusaSlicer slices for the MK3.5 as **binary G-code** (`.bgcode`) by default. The release build converts such a file
on the printer before it prints, and the G-code replaces it on the card (a file without checksums stays next to it); builds without `BGCODE` cannot print it. To skip the wait, untick *Printer Settings >
General > Supports binary G-code* before exporting.

## Loading it

1. Download `MK3.5ish_PrusaSlicer.ini` from
   [`slicer/`](https://github.com/pvyleta/Prusa-Firmware/tree/MK3/slicer) in the repository (releases carry only
   the firmware).
2. In PrusaSlicer: **File > Import > Import Config Bundle…** and pick the file.
3. The import selects the printer *Original Prusa i3 MK3.5ish* and the print preset *0.20mm SPEED @MK3.5ish 0.4*;
   the nozzle variants appear as separate printers. Pick an *@MK3.5ish* print preset to keep Z at 16 mm/s.
   If the MK3.5 profiles are missing, tick the *Original Prusa MK3.5* in the Configuration Wizard
   (Prusa FFF printers) so that PrusaSlicer loads them; you don't have to use that printer.
   If you print through PrusaLink or OctoPrint,
   add the printer again as a physical printer with this preset.

To update, import the new file the same way: a preset with the same name is overwritten. Copy it under
another name first if you changed it and want to keep your edits.

Bundles from before 2026-12-29 set the printer's *Z offset* to -0.05 mm. It is now 0, as in Prusa's profiles, so the first
layer prints 0.05 mm higher than before: check Live Z after the update.

Older bundles had a print preset *0.30mm FAST @MK3.5ish*. An import does not remove it: delete it if you don't use it.

Bundles from before the MK3.5ish name used "MK3S PRO" in their preset names. Importing this one adds the
MK3.5ish presets next to them; delete the old ones afterwards.

PrusaSlicer has no update channel for profiles outside Prusa's own repositories, so the import is manual.
