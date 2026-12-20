---
title: PrusaSlicer profile
---

# PrusaSlicer printer profile

The firmware prints G-code from the stock *Original Prusa i3 MK3S & MK3S+* profile as before. The
fork's own printer profile adds what the new features need from the slicer:

- **Bed weight for the Y shaper (`M74`).** After every layer the slicer tells the printer how many grams
  are on the bed, so the Y shaper frequency follows the heavier bed: After layer change G-code
  `{if ! spiral_vase}M74 W[extruded_weight_total]{endif}` (the same line as Prusa's MK4 profiles), and
  `M74 W0` in the start G-code. `M74` needs a build with `ACCEL_ADXL345` and `FTS_STEPPER`; other builds
  answer `Unknown command` on the serial line and print on. Without `M74` (stock profile) the weight is 0,
  and homing sets it back to 0.
- **Machine limits** 3,000 mm/s² for X and Y, and 3,000 for extruding and
  travel moves (stock profile: 1,000 and 1,250), 250 mm/s for X and Y (stock: 200) and 8 mm/s jerk as in
  stock. The firmware accepts more than 2,500 mm/s² and 200 mm/s only in `FTS_STEPPER` builds (up to
  4,000 and 300, see [Input shaping](input-shaping.md)); other builds cap X and Y at 2,500 and 200, as stock
  does. Silent mode keeps the stock 960 mm/s² and 100 mm/s. Maximum junction deviation 0.013 mm, the
  firmware's default (`M205 J`, issue #141): PrusaSlicer 2.9.4 and later then estimate print time (and the
  `M73` remaining time the printer shows) with junction deviation instead of jerk, as for the MK4. With the
  *Marlin (legacy)* G-code flavour PrusaSlicer does not write `M205 J`, so the firmware keeps its own value.

- **Print profile *0.30mm FAST @MK3S PRO*** (0.4 mm nozzle, shown only for this printer): Prusa's
  *0.30mm DRAFT @MK3* with 3,000 mm/s² for perimeters, infill and travel, 1,800 for the outer wall,
  2,000 for top surfaces, 1,000 for bridges and 800 for the first layer, travel at 250 mm/s, the outer wall at 100 mm/s, aligned seams, and a
  15 mm³/s flow limit (the filament profile's own limit still applies: stock Generic PETG is 8, the
  PETG @MK3S PRO profiles below 12). Meant for `FTS_STEPPER` builds, where input shaping should damp ringing at these accelerations (not yet checked
  in a print).

- **Filament profiles *Generic PETG @MK3S PRO* and *Prusament PETG @MK3S PRO*** (0.4 mm nozzle, shown
  only for this printer): Prusa's profiles with the flow limit raised from 8 to 12 mm³/s. Temperatures
  and everything else stay stock (Generic 240 °C, Prusament 250 °C). The stock profiles stay available
  next to them. Not yet checked in a print.

  Flow tests on the owner's printer (stock V6, brass 0.4 mm nozzle, Prusament PETG at 240 °C and PLA at
  215 °C, bed off, 150 mm or 20 s of filament per step extruded into the air, nozzle temperature logged
  every second): with both filaments the extruder first clicked at 20 mm³/s (PETG ran 16 without a click). The heater block
  dipped only 2 to 3 °C and recovered within about 15 s, with the heater at most about 75 % (PETG) and
  55 % (PLA) on, so the limit is how fast the hotend melts the plastic, not the heater. 12 mm³/s for PETG
  leaves room for the back pressure of a real print. Stock PLA profiles already allow 15, so there is no
  PLA profile here; more flow would need a hotter nozzle or a high-flow hotend.

- **Prusa's MK3.5 print profiles.** The MK3.5 is the same frame, extruder and hotend with input shaping,
  so its print profiles (*0.20mm SPEED @MK3.5 0.4*, *0.20mm STRUCTURAL @MK3.5 0.4*, *0.15mm SPEED*,
  *0.10mm FAST DETAIL* and the ones for other nozzles) fit this printer. The printer notes carry
  `PRINTER_MODEL_MK3.5` so PrusaSlicer shows them next to the MK3 ones. They ask for up to 4,000 mm/s²;
  the machine limits above cap that at 3,000, in the printer and in the time estimate. They label objects
  with `M486`, which `FTS_STEPPER` builds skip quietly (no object cancel), and write arcs as `G2`/`G3`.
  The printer model stays *MK3S*, so the filament profiles are the MK3 ones with stock temperatures, not
  Prusa's hotter MK3.5 PLA profiles.
- **Pressure advance from the MK3.5 values.** With `MK3.5` in the printer notes, Prusa's filament
  profiles send `M572 S` (Klipper / Buddy syntax, e.g. PLA 0.035, PETG 0.052 with a 0.4 mm nozzle)
  instead of `M900 K`. `FTS_STEPPER` builds take `M572 S` as `M900 K` (same unit). Other builds answer
  `Unknown command` and print without pressure advance: use the stock profile with them.
- **Printers for 0.25, 0.6 and 0.8 mm nozzles**, *Original Prusa i3 MK3S PRO 0.25 nozzle* and so on, with
  the same changes and Prusa's nozzle settings (layer heights, retraction, default print profile).

Everything else is the stock MK3S profile from PrusaSlicer 2.9, so Prusa's MK3 print and filament
profiles stay available for it. The profile has `PRINTER_FIRMWARE_MK3S_PRO` in its printer notes for print
or filament profiles that should only show up with this firmware.

Input shaper, pressure advance and tone cancelling settings are not in the profile: they are stored in the
printer (`M593`, `M900`, `M594` and `M500`), and filament profiles override pressure advance with
`M572 S` as above.

## Loading it

1. Download `MK3S_PRO_PrusaSlicer.ini` from the release of the firmware you flash, or from
   [`slicer/`](https://github.com/pvyleta/Prusa-Firmware/tree/MK3/slicer) in the repository.
2. In PrusaSlicer: **File > Import > Import Config Bundle…** and pick the file.
3. The import selects the printer *Original Prusa i3 MK3S PRO* and the print preset *0.30mm FAST @MK3S PRO*;
   the nozzle variants appear as separate printers. Pick another print preset for slower, finer prints.
   If you print through PrusaLink or OctoPrint,
   add the printer again as a physical printer with this preset.

To update, import the new file the same way: a preset with the same name is overwritten. Copy it under
another name first if you changed it and want to keep your edits.

PrusaSlicer has no update channel for profiles outside Prusa's own repositories, so the import is manual.
