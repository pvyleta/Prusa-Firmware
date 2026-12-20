---
title: Pressure advance
---

# Pressure advance on the new stepper

[Home](index.md) · needs the build option `FTS_STEPPER` · sim only

Stock Linear Advance 1.5 runs its own extruder interrupt between the steps of the stock stepper. That does
not fit the new stepper's 1 ms slices, so the new stepper does pressure advance the way Klipper does: the
extruder gets an extra offset of K times its speed, worked out in the generator.

- Same unit and meaning of K as Linear Advance 1.5 (mm of filament per mm/s), so `M900 K` values from
  your slicer carry over. The Tune menu works as in stock.
- `M572 S<k>` (the syntax of Klipper and Prusa's 32-bit printers) sets the same K, so the values in
  PrusaSlicer's MK3.5 filament profiles (same extruder and hotend, e.g. PLA 0.035, PETG 0.052) carry over too.
  Prusa's Buddy firmware (MK3.5, MK4) averages the speed with a triangle over 40 ms (Klipper's
  smooth time, `M572 W`); this firmware uses a flat 40 ms average. The advance at a steady speed is the
  same; corners are smoothed a little more here. `M572 W` and `D` are ignored.
- It applies to the same moves as stock: extruding XY moves, not retracts or Z hops.
- The speed is averaged over 40 ms (Klipper's default smooth time). So every axis is delayed by at least
  20 ms on the new stepper, also without a shaper.
- Once the extruder stops, the advance is back to exactly zero: net extrusion never changes.
- K is capped at 1 s; the advance moves at most 20 steps per ms.
- With `M593 S0` the stock stepper and stock Linear Advance 1.5 are used again.

In the MK404 simulator with K 0.05 and MZV, a print made the same net extruder steps as stock, with a
lead of 35 steps where stock LA 1.5 leads by 33. Not yet tried on a printer.

Cost: 1.2 KB flash, 96 B RAM; about 2.5 % more CPU while advancing, nothing with K 0.
