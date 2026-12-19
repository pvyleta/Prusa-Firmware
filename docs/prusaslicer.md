---
title: PrusaSlicer profile
---

# PrusaSlicer profiles

The firmware prints G-code from the stock *Original Prusa i3 MK3S & MK3S+* profile as before. The
fork's own printer profile adds what the new features need from the slicer:

- **Bed weight for the Y shaper (`M74`).** After every layer the slicer tells the printer how many grams
  are on the bed, so the Y shaper frequency follows the heavier bed: After layer change G-code
  `{if ! spiral_vase}M74 W[extruded_weight_total]{endif}` (the same line as Prusa's MK4 profiles), and
  `M74 W0` in the start G-code. `M74` needs a build with `ACCEL_ADXL345` and `FTS_STEPPER`; other builds
  answer `Unknown command` on the serial line and print on. Without `M74` (stock profile) the weight is 0,
  and homing sets it back to 0.
- **Machine limits** 4,000 mm/s² for X, 3,000 for Y (the heavier bed), 4,000 for extruding and travel moves
  (stock profile: 1,000 and 1,250; the printer holds each move to the limit of the axes it uses), 200 mm/s and 8 mm/s jerk as in stock. The firmware accepts 4,000 only in `FTS_STEPPER` builds
  and caps other builds at 2,500, as stock does. Silent mode keeps the stock 960 mm/s² and 100 mm/s.
- **Print profile *0.30mm FAST @MK3S PRO*** (0.4 mm nozzle): a fast 0.30 mm profile based on Prusa's
  *0.30mm DRAFT @MK3*, with 4,000 mm/s² for perimeters, infill and travel, 2,500 for the outer perimeter
  and top surfaces, 800 for the first layer and 1,000 for bridges, and a 15 mm³/s flow limit (the
  filament profile's own limit still applies: Generic PETG is lower). It shows up only for this printer.

Everything else is the stock MK3S profile from PrusaSlicer 2.9, so Prusa's print and filament profiles
stay available for it. The profile has `PRINTER_FIRMWARE_MK3STEROIDS` in its printer notes for print or
filament profiles that should only show up with this firmware.

Input shaper, pressure advance and tone cancelling settings are not in the profile: they are stored in the
printer (`M593`, `M900`, `M594` and `M500`). Filament profiles keep their `M900 K` values.

## Loading it

1. Download `MK3S_PRO_PrusaSlicer.ini` from the release of the firmware you flash, or from
   [`slicer/`](https://github.com/pvyleta/Prusa-Firmware/tree/MK3/slicer) in the repository.
2. In PrusaSlicer: **File > Import > Import Config Bundle…** and pick the file.
3. Select the printer *Original Prusa i3 MK3S PRO* and, for fast prints, *0.30mm FAST @MK3S PRO*. If you print through PrusaLink or OctoPrint,
   add the printer again as a physical printer with this preset.

To update, import the new file the same way: presets with the same name are overwritten. Copy it under
another name first if you changed it and want to keep your edits.

PrusaSlicer has no update channel for profiles outside Prusa's own repositories, so the import is manual.
