---
title: 0.9° steppers and driver tuning
---

# 0.9° steppers and driver tuning

[Home](index.md)

## Stepper types

Settings > HW Setup > Custom steppers has a type per axis: *Prusa* (stock 1.8°), *Moons* (MS17HA2P4100)
and *OMC* (17HM15-0904S). A 0.9° motor runs at half the microsteps (X, Y and Z 8 instead of 16, E 16 instead
of 32), so steps/mm stay as stock and the Einsy does not have to make twice as many steps. Selecting a type
applies it at once and stores it.

Use the same motor type on X and Y: some feed rates are shared between the two axes.

## Chopper timing

Each axis has a chopper submenu with toff, hysteresis start and end, blanking time, PWM sync and run /
hold current. The values are applied when you leave the menu and stored in the EEPROM. During a print,
Tune > Custom steppers only offers sync and the currents; the timing values cannot change mid-print.

For tests without writing the EEPROM, use `TMC_SET_CHOP_<axis> toff hstr hend tbl [sync]` and
`TMC_SET_CUR_<axis> run [hold]` (see the [G-code reference](gcode.md)).

On the author's printer several chopper sets (2 2 0 2, 3 5 1 2, 4 4 0 2, 3 4 0 1, 2 4 0 1) sounded within
1-2 dB of each other; the TMC2130 cannot show the coil current, so proper tuning needs a scope.

## Currents

Run and hold currents are stored per axis. Higher currents give more torque but make crash detection
less sensitive; see [Crash detection tuning](crash-detection.md).

## Checked X/Y homing

After a passed selftest (and a restart, the first time) the firmware knows the motor phase (the driver's position
within one electrical period: 0.64 mm on 1.8° motors, 0.32 mm on 0.9° ones) at the X and Y end stops, and homing lines
the axis up with it, so home is the same place every time. Homing now checks itself, like Prusa's MK3.5 firmware: the
phase must be within a third of a period of the stored one, and the axis must have stopped about where the touch before
did (at most 0.3 mm earlier or 3 mm later, 1.5 mm on 0.9° motors). Otherwise it touches again, up to 8 slow touches. A
good home takes as long as before. If all 8 touches agree with each other but not with the stored phase in three homes
in a row (a new motor, a moved pulley), the new phase is stored. Until then, or if they never agree, homing ends as it did before, with `homing
X: touches differ` on the serial line. 0.9° motors are now lined up as well; before, most were not.

Measured on an MK3S with 0.9° motors, 21 cold homes per axis. Before, X stalled at three spots and Y at two, 0.08 mm (one
full motor step) apart, and X was not lined up. With the check, every home ended at the stored phase: X took one slow
touch each time, Y one in 16 homes, two in 4 and three in 1. The motor slipped two or three periods (0.64 or 0.96 mm) at
the stop.

That only showed the motor phase, not where the carriage was. On 2026-12-24 the edge of the steel sheet was found with
the PINDA after each X home (this repeats within 0.04 mm): X landed up to 1.3 mm apart. The 0.9° homing threshold
reported the stall late; the motor slipped a varying number of periods, which the phase cannot show. The threshold is now
in the middle of the range where home repeats: -1 on X and -3 on Y (4 before; MK3S variant only). The selftest keeps the
old one, so its belt status numbers stay comparable. Y's place cannot be measured this way: there the counted position
of the touches shows the slips. With the new values 40 of 40 X homes landed within 0.03 mm, and all 40 Y homes took one
touch without the steady two-period slip of before (cold printer). 1.8° motors are unchanged and were not measured.

Status: on the printer with 0.9° motors; sim only (MK404) with 1.8° motors.

## Faster, self-tuning X/Y homing

Build option `HOMING_AUTOTUNE`: on in the daily build, off by default. X and Y home at the speeds of Prusa's MK3.5 (70 mm/s, 1.8° motors) and
MK4 (62 mm/s, 0.9° motors). As on those printers, the printer finds the StallGuard threshold itself:

- The first home of each axis touches the end stop with the thresholds 4 down to -8, up to 5 times each, and stores
  the middle of the range that works in the EEPROM. The display says "Calibrating home" meanwhile.
- A threshold is good if the touches stop where the last one did. A slip that is the same every time counts as bad too,
  because each slip makes the next touch go one electrical period further. A threshold that always stops a little before
  the end stop shows in the comparison with the higher ones.
- Lower thresholds report the stall a little earlier: 0.25 mm between 2 and -8 on X of the owner's printer. Home then
  goes to the calibrated motor phase next to the stop, so with a calibrated phase the middle is taken of the thresholds
  that stop within a third of an electrical period of it.
- The axis is tuned again when the motor type changes, or when three touches of one home slip. Never while a print is
  recovered after a crash or a power panic: an axis without a stored value then homes the old way.
- The home that tunes never changes the stored motor phase; a later one still can, as described above. The phase
  calibration (`G28 X C`, selftest) never tunes.
- If fewer than two thresholds in a row work, homing stays as in a build without the option until the next restart, and
  a stored value is forgotten.
- `M924` prints the tuned values (127: none), `M924 T` forgets them, `M924 X<n> Y<n>` sets fixed ones until the restart.

The rule was checked against 245 homes measured on the owner's printer at 41.7 mm/s (issue #239): it rejects the
thresholds at which home landed 0.3 to 1.3 mm off because the motor slipped.

Status: on the printer with 0.9° motors and `FTS_STEPPER`, cold (2026-12-25). Sim only (MK404): with
1.8° motors, and no tuning after a crash. With `FTS_STEPPER=OFF` (the stock stepper) it was sim-tested on MK3 before issue #201; CI now runs it only with `FTS_STEPPER`. Not tested: warm, and power panic recovery. Tuning took 19 to 28 s per axis; three rounds gave X -3, -5, -5 and Y -6 each time. Then 40 of 40 X
homes ended within 0.03 mm (sheet edge) and 40 of 40 Y homes ended without a slip in time, touch position and phase. A
home from 60 mm takes about 1.7 s on X (2.4 s before) and 1.8 s on Y (2.5 s before).

## Linearity correction

Settings > Lin. correction sets the correction per axis, as in stock, and adds a choice of wave algorithm:
the stock one or a *constant torque* variant. The algorithm applies to all four motors. On the author's
printer the stock algorithm worked best at 20 and constant torque at 25, both sounding the same; at a
40 mm/s diagonal, constant torque 25 was 5 dB quieter than no correction. Values of 60 and above were
louder than no correction.

`TMC_SET_WALG 0|1` switches the algorithm and `TMC_SET_WAVE_<axis> n` the value without touching the EEPROM.

## Normal and stealth mode

As in stock, Settings > Mode, or `M914` (normal) / `M915` (stealth). Stealth mode has no crash detection.
On the author's printer stealth was louder at some speeds and quieter at others, so it runs in normal mode.
