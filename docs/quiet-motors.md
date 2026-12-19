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
together). It also uses less CPU than the earlier `FTS_FINE` option. On the author's printer since 2026-12-19
(test build 12, together with `FTS_HARMONICS`): motion and sound tests without filament, no print yet.

## Tone cancelling (`FTS_HARMONICS`, `M594`)

A stepper's torque is not perfectly even over one electrical turn, so a motor moving at constant speed
hums at that rate and its multiples. When such a tone hits a frame resonance it gets loud: on the author's
printer, Y at 50 mm/s was by far the loudest speed because its 2nd harmonic (312 Hz) sat on the Y frame
resonance.

`M594` shifts each X / Y step slightly, by an amount that depends on the motor's electrical angle, to
cancel the 1st and 2nd harmonic:

```
M594 Y C100 D8 R1           ; 2nd harmonic, amplitude 0.100 step, phase 8°, angle falls with position
M594 Y C100 D8 R1 F45 S50 H110    ; same, faded in from 45 to 50 mm/s and off from 110 mm/s
M594 E0                     ; off (E1: on again); setting X or Y turns it on
M500                        ; store E, A, B, C, D and R (not F, S, H)
```

It can also be switched on and off in Settings > Input shaping > Tone cancel, which stores the choice
right away. On a blank EEPROM it is off, with the values measured on the author's printer as defaults
(`X C99 D171 R0`, `Y C100 D8 R1`, OMC 0.9° motors).

Results on Y, 2nd harmonic only:

| Y speed | grid build (`M594 Y C150 D11 R1`) | `FTS_EVENT` build (`M594 Y C100 D8 R1`) |
|---|---|---|
| 30 mm/s | 9.8 dB louder | 0.8 dB quieter |
| 40 mm/s | 0.3 dB quieter | 4.8 dB quieter |
| 50 mm/s | 9.1 dB quieter | 21.1 dB quieter |
| 60 mm/s | 4.8 dB quieter | 13.8 dB quieter |
| 80 mm/s | 0.1 dB quieter | 6.0 dB quieter |
| 100 mm/s | 0.7 dB quieter | 1.8 dB quieter |
| 130 mm/s | 2.4 dB louder | 0.3 dB louder |

On the plain 62.5 µs grid the shifted steps get rounded and make new tones at low speed. With `FTS_EVENT`,
which makes every shifted step at its exact time, those are gone. That is why `FTS_HARMONICS` belongs
together with `FTS_EVENT`. The two columns were measured on different days with different settings.

Limits: only on axes at 8 microsteps (0.9° motors), and keep H at
or below about 150 mm/s with `FTS_EVENT` because of CPU time. Finding the amplitude and phase for your
printer takes sound measurements.
