---
title: Quieter motors
---

# Quieter motors

[Home](index.md)

Measured with a microphone next to the author's printer with 0.9° motors; dB values are relative.

## Linearity correction and constant torque

See [0.9° steppers and driver tuning](steppers.md#linearity-correction): constant torque at 25 made a
40 mm/s diagonal 5 dB quieter than no correction.

## Exact step timing (`FTS_EVENT`)

The plain new stepper makes steps on a 62.5 µs grid. `FTS_EVENT` drops the grid: every X and Y step comes
from its own timer interrupt at its exact time (within about 1 µs, up to 10 µs when X and Y fall due
together). It also uses less CPU than the earlier `FTS_FINE` option. Runs on the author's printer.

## Tone cancelling (`FTS_HARMONICS`, `M594`)

A stepper's torque is not perfectly even over one electrical turn, so a motor moving at constant speed
hums at that rate and its multiples. When such a tone hits a frame resonance it gets loud: on the author's
printer, Y at 50 mm/s was by far the loudest speed because its 2nd harmonic (312 Hz) sat on the Y frame
resonance.

`M594` shifts each X / Y step slightly, by an amount that depends on the motor's electrical angle, to
cancel the 1st and 2nd harmonic:

```
M594 Y C150 D11 R1          ; 2nd harmonic, amplitude 0.150 step, phase 11°, angle falls with position
M594 Y C150 D11 R1 F45 S50 H110   ; same, faded in from 45 to 50 mm/s and off from 110 mm/s
```

Results on Y (2nd harmonic only): 50 mm/s 9.1 dB quieter, 60 mm/s 4.8 dB quieter, little change at most
other speeds, but louder at 20-30 mm/s on the plain 62.5 µs grid. That is why `FTS_HARMONICS` belongs
together with `FTS_EVENT`, which makes the shifted steps exactly.

Limits: only on axes at 8 microsteps (0.9° motors), RAM only (send it again after homing), and keep H at
or below about 150 mm/s with `FTS_EVENT` because of CPU time. Finding the amplitude and phase for your
printer takes sound measurements.
