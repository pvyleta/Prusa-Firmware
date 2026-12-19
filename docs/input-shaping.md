---
title: Input shaping
---

# Input shaping

[Home](index.md) · needs the build option `FTS_STEPPER`

## What it does

A printer frame rings after every sharp change of speed, which shows up as ripples next to corners.
Input shaping splits each move into a few slightly delayed copies whose ringing cancels. The fork has
the six shapers Klipper has: ZV, MZV, ZVD, EI, 2HUMP_EI and 3HUMP_EI, each with its own frequency for
X and Y.

## How it works on an 8-bit board

The stock stepper makes each step in its own interrupt and works out the timing there, which leaves no
room for a shaper. The new stepper works in three stages:

1. A generator turns the planner's moves into the distance each axis covers in each millisecond.
2. The shaper mixes delayed copies of those per-millisecond distances (3 to 9 taps per axis, depending on
   the shaper). Its cost does not depend on the step rate.
3. A step interrupt spreads each millisecond's steps evenly (`FTS_STEPPER`), or makes every step at its
   exact time (`FTS_EVENT`).

No step is gained or lost on the way. Print moves use the new stepper; homing, probing and
calibration always use the stock one. The two hand over only when the motors stand still.

## Faster mesh bed levelling

With a shaper on both X and Y (and not in silent mode), `G80` moves between the probe points on the new
stepper, shaped, at 200 mm/s (capped by `M203`) and 3000 mm/s² (not capped by `M201` X / Y). The shaper
is expected to leave the frame still when the probe goes down; the simulator does not model the frame,
so this is not measured yet. On a Z-calibrated printer the `FTS_STEPPER` build also raises Z to the probe
height during that move instead of before it. Going down to the bed and the measurement itself are the stock code on the
stock stepper. In the MK404 simulator a 7x7 `G80` on a calibrated printer takes 37.6 s instead of 44.1 s,
with the same mesh and the same probe positions as stock.

## Acceleration limit

`FTS_STEPPER` builds accept up to 4,000 mm/s² for X and Y in `M201` (stock and other builds: 2,500).
Stock stays at 2,500 because higher accelerations ring; the shaper takes that out. The default stays
1,000 until the slicer or `M201` raises it. Whether the motors keep their steps at 4,000, and how crash
detection behaves there, has not been tested on the printer yet. Silent mode stays at 960 mm/s².

## Setting it up

1. Measure the resonance frequency of X and Y. The firmware cannot read an accelerometer itself; one way
   is to run Klipper's resonance test once with an accelerometer, or to read ringing tests by eye.
2. Set them: Settings > Input shaping (Shaper on/off, Type, X Hz, Y Hz; stored right away), or
   `M593 T2 X57 Y40.4` and `M500` to store.
3. `M593` without parameters reports the settings; `M593 S0` sends print moves back to the stock stepper,
   which is the quickest way to compare.

## Results

In the MK404 simulator, a fast single-axis move left 45 µm of ringing at 57 Hz on stock and 0.6 µm with
MZV (simulated resonator, not a real frame). With no shaper (`M593 T0`) the new stepper makes the same
steps as stock, within one step on the XY path. It runs on the author's printer.

Cost: about 12 KB of flash and 1 KB of RAM over the stock build.

Design notes, measurements and the test harness: `prototype/input_shaping/README.md` in the repository.
