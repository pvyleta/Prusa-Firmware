---
title: Quieter motors
---

# Quieter motors

[Home](index.md)

Measured with a microphone next to the author's printer with 0.9° motors; dB values are relative.

## Linearity correction and constant torque

See [0.9° steppers and driver tuning](steppers.md#linearity-correction): constant torque at 25 made a
40 mm/s diagonal 5 dB quieter than no correction.

## Exact step timing

The new stepper first made its steps on a 62.5 µs grid. Since issue #201 it has no grid: every X and Y step comes
from its own timer interrupt at its exact time (within about 1 µs, up to 10 µs when X and Y fall due
together). On the author's printer since 2026-12-19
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
right away. On a blank EEPROM (and after `M502`) it is on, with the values measured on the author's printer as defaults
(`X C99 D171 R0`, `Y C100 D8 R1`, OMC 0.9° motors).

Results on Y, 2nd harmonic only:

| Y speed | the earlier grid build (`M594 Y C150 D11 R1`) | exact step timing (`M594 Y C100 D8 R1`) |
|---|---|---|
| 30 mm/s | 9.8 dB louder | 0.8 dB quieter |
| 40 mm/s | 0.3 dB quieter | 4.8 dB quieter |
| 50 mm/s | 9.1 dB quieter | 21.1 dB quieter |
| 60 mm/s | 4.8 dB quieter | 13.8 dB quieter |
| 80 mm/s | 0.1 dB quieter | 6.0 dB quieter |
| 100 mm/s | 0.7 dB quieter | 1.8 dB quieter |
| 130 mm/s | 2.4 dB louder | 0.3 dB louder |

On the 62.5 µs grid of the earlier builds the shifted steps got rounded and made new tones at low speed. With
every shifted step at its exact time those are gone. The two columns were measured on different days with different settings.

Limits: the defaults have no speed band (on at every speed); the CPU numbers in the prototype README
(`diagmax`, up to 71 % stepper CPU) are with it on at every speed, and a band (H) only saves CPU. Finding the amplitude
and phase for your printer takes sound measurements.

### Stock 1.8° motors (16 microsteps)

`M594` also works on axes at 16 microsteps, which is how the stock motors run (Settings > HW Setup >
Custom steppers > *Prusa*). There one electrical period is 64 steps (0.64 mm) instead of 32 (0.32 mm),
so for the same speed every tone sits at half the frequency: the 2nd harmonic of a stock motor is at
the frequency of a 0.9° motor's 1st, 3.125 Hz per mm/s (312 Hz at 100 mm/s).

- Only the 2nd harmonic (`C`, `D`): the table covers 32 steps, which at 16 microsteps is half an
  electrical period. `A` other than 0 is left out, with an error message. On the author's printer
  the 1st harmonic could not be cancelled anyway.
- `A` and `C` are in 1/1000 of 1/32 electrical period, which is one step at 8 microsteps and two at 16,
  so the same values ask for the same correction of the motor's electrical angle at either
  resolution. `C100` at 16 microsteps shifts the steps by 0.2 step. At 16 microsteps `C` goes up to 240 (0.48 step,
  what the table can hold); above that 240 is used, with an error message.
- The step rate is the same as on 0.9° motors at 8 microsteps (100 steps/mm), so the CPU cost is too.
- Changing the motor type in Custom steppers builds the table again for the new microsteps.

**Not measured on a stock motor.** The defaults are the values measured on the author's 0.9° motors.
They are a starting point, not a result: both of the author's motors (X and Y) wanted almost the same
correction as a function of the driver's electrical angle (100 at 171° and 188°), which fits a cause
in the driver or in that motor model, but two motors of one type cannot tell which. If the cause is
the driver, a stock motor wants about the same values; if it is the motor, the amplitude and the phase
can be anything, and a wrong phase makes the tone louder (on the author's X, Y's setting made the 2nd
harmonic 6 dB louder). So try it at the loudest speed, and keep it only if it is quieter there and
nothing else got louder. To tune: find the loudest Y (or X) speed, then step `D` in 30° steps at
`C100`, take the quietest, then try `C` 50 to 200.

### Z

`M594 Z` works the same way on the two Z motors (stock 1.8°, 16 microsteps, one driver, 6.25 electrical
periods per mm). Event stepping makes every Z step at its own time for this (before, Z steps close to
the 1 ms tick went out together with it, up to 190 µs early). Measured on the author's printer at
12 mm/s, the Z speed limit and the homing speed, where nearly all of the Z sound is the 2nd harmonic
(150 Hz):

| Z 12 mm/s | total |
|---|---|
| stock stepper | -59.7 dB |
| exact Z steps, `M594` off | -58.8 dB |
| `C100` at `D` 0 / 90 / 180 / 270 | -54.8 / -58.7 / -64.8 / -58.0 dB |
| `D180`: `C50` / `C100` / `C200` | -61.7 / -65.9 / -69.1 dB |

`M594 Z` is on by default with these values, but only below 14 mm/s (`C200 D180 R0`, `H14`; `M594 Z C0` turns it
off, `M594 Z H0` lets it act at every speed). It acts on homing too. Loudness as heard (ISO 532-1, `Z` homing from
100 mm, three times each, 2026-12-25), off / on:

| Homing at | off | on |
|---|---|---|
| 12 mm/s (`M203 Z12`, as slicer profiles for the stock MK3S set) | 20.1 sone | 8.4 sone |
| 16 mm/s (the default limit) | 5.7 sone | 6.6 sone |

At 16 mm/s 14 other pairs of `C` and `D` were tried and none beat off. The height at which homing stops is the same
with it on and off (0.24 to 0.25 mm). At 6.7 mm/s, the slow second touch, the loud tone is the 4th harmonic
(167 Hz), which `M594` does not have.
Cost: about 1.1 KB of flash and 98 B of RAM; a Z move alone takes about 11 points more stepper CPU
(simavr: 28.5 to 39.6 %), a travel with a Z lift about 4.5.

Z faster instead (Z 20 to 120 mm and back, cold motors, empty bed, `M594` off / on):

| Z speed | 12 mm/s | 16 | 20 | 24 | 28 |
|---|---|---|---|---|---|
| `M594` off | -58.0 | -72.0 | -72.2 | -70.4 | -69.6 dB |
| `M594` on | -68.6 | -72.4 | -72.7 | -70.8 | -69.4 dB |

No lost steps (PINDA trigger height unchanged) and no clicking up to 28 mm/s. At 16 mm/s `M594` makes no difference in dB and sounds worse
(tones at 1.6 and 2 kHz). The MK3S default Z limit (`M203`) is 16 mm/s, and Z homing makes its long move down at 16 mm/s (`Z_HOMING_FAST_FEEDRATE`).
The slow touches that set Z zero and the mesh points (6.7 and 3.3 mm/s) and Calibrate Z's push
against the top (12 mm/s, `Z_CALIBRATE_FEEDRATE`) keep their speeds. Z moves that ask for more than
12 mm/s and were capped at 12 so far get faster: G80's lifts and its descent to each point (13.3 mm/s),
the retract after homing's first touch and the pause / filament change / power panic lifts (16 mm/s). A printer with settings stored in EEPROM keeps its
old limit until `M203 Z16` and `M500` (or a factory reset of the settings).

In MK404 (whose motors are 1.8° at 16 microsteps) `ci/sim_tests.py` checks that at 16 microsteps the
step times carry the shift `M594` asks for and that it is the same shift in electrical angle as at
8 microsteps (`C100`: 100.3 at -172.1° vs 99.8 at -171.8°).
