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
3. The step interrupts make every X and Y step of that millisecond at its exact time (Z too; fast E steps
   a few at a time, up to 0.1 ms early).

No step is gained or lost on the way. Every move uses the new stepper. Homing, probing and
calibration moves run on it unshaped and undelayed, and stop at the step that sees the end stop.

## Faster mesh bed levelling

With a shaper on both X and Y (and not in silent mode), `G80` moves between the probe points on the new
stepper, shaped, at 200 mm/s (capped by `M203`) and 3000 mm/s² (not capped by `M201` X / Y). The shaper
is expected to leave the frame still when the probe goes down; the simulator does not model the frame,
so this is not measured yet. On a Z-calibrated printer the `FTS_STEPPER` build also raises Z to the probe
height during that move instead of before it. Going down to the bed and the measurement itself are the stock code; their moves run on the new
stepper, unshaped. In the MK404 simulator a 7x7 `G80` on a calibrated printer takes 38.5 s instead of 43.9 s,
with the same mesh and the same probe positions as stock.

## Acceleration limit

`FTS_STEPPER` builds accept up to 4,000 mm/s² for X and Y in `M201` (stock and other builds: 2,500).
Stock stays at 2,500 because higher accelerations ring; the shaper takes that out. The default stays
1,000 until the slicer or `M201` raises it. Whether the motors keep their steps at 4,000, and how crash
detection behaves there, has not been tested on the printer yet. Silent mode stays at 960 mm/s².

## Travel speed limit

`FTS_STEPPER` builds accept up to 300 mm/s for X and Y in `M203` (stock: 200); the default stays 200,
so only G-code that asks for more (the slicer's machine limits, `M203`) goes faster. Silent mode stays
at 100 mm/s.

- Step rate: 300 mm/s is 30 kHz at 100 steps/mm, on stock 1.8° motors (16 microsteps) and 0.9° motors
  (8 microsteps) alike. In MK404 the daily build runs passes at 300 and 400 mm/s with the 1 ms tick on
  time (latest tick boundary 51 and 70 us, as at 200 mm/s); at 500 mm/s it starts to strain (396 us) and
  at 600 mm/s the time line shifts. `ci/sim_tests.py` checks 300 mm/s passes (`*_travel`).
- Motor torque sets the real limit. A 0.9° motor runs at twice the electrical frequency of a stock motor
  at the same speed, so at 24 V its current, and with it its force, falls off sooner. A simulation of
  the OMC 17HM15-0904S (6 Ω, 12 mH, 0.36 Nm) with ideal current control gives for Y at run current 24 about 32 N up to
  150 mm/s, 30 N at 200, 26 N at 250 and 22 N at 300 mm/s, about 9 % less when the motor is 60 °C warmer; Y needs
  roughly 10 to 11 N at 4,000 mm/s² with a print on the bed. That is an ideal case, not a measurement: a print on the
  author's printer shifted in Y, cause not proven (issue 315). Stock 1.8° motors keep more of their force at these speeds.
- Crash detection: when the current falls off at speed, the stallGuard reading falls too, so false
  crash alarms are possible above about 200 mm/s. Not tested on the printer yet.

## Setting it up

1. Measure the resonance frequency of X and Y. With an ADXL345 on the Einsy board (builds with
   `ACCEL_ADXL345`, like the release build): Settings > Input shaping > Calibrate, or `M957`. Without one,
   run Klipper's resonance test once with an accelerometer, or read ringing tests by eye.
2. Set them: Settings > Input shaping (Shaper on/off, Type, X Hz, Y Hz; stored right away), or
   `M960 T2 X57 Y40.4` and `M500` to store.
3. `M960` without parameters reports the settings; `M960 S0` turns the shaping off and `M960 S1`
   on again, which is the quickest way to compare.

## Results

In the MK404 simulator, a fast single-axis move left 45 µm of ringing at 57 Hz on stock and 0.6 µm with
MZV (simulated resonator, not a real frame). With no shaper (`M960 T0`) the new stepper makes the same
steps as stock, within one step on the XY path. It runs on the author's printer.

Cost: about 12 KB of flash and 1 KB of RAM over the stock build.

Design notes, measurements and the test harness: `prototype/input_shaping/README.md` in the repository.
