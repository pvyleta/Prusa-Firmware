---
title: 0.9° steppers and driver tuning
---

# 0.9° steppers and driver tuning

[Home](index.md)

## Stepper types

Settings > HW Setup > Custom steppers has a type per axis: *Prusa* (stock 1.8°), *Moons* (MS17HA2P4100)
and *OMC* (17HM15-0904S). A 0.9° motor runs at 8 microsteps instead of 16, so steps/mm stay as stock and
the Einsy does not have to make twice as many steps. Selecting a type applies it at once and stores it.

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

After a passed selftest the firmware knows the motor phase (the driver's position within one electrical period:
0.64 mm on 1.8° motors, 0.32 mm on 0.9° ones) at the X and Y end stops, and homing lines the axis up with it, so home
is the same place every time. Homing now checks itself, like Prusa's MK3.5 firmware: the phase must be within a third
of a period of the stored one, and the axis must have stopped about where the touch before did (at most 0.3 mm earlier
or 3 mm later; the motor slips up to about 1 mm at the stop before the driver notices). Otherwise it touches again, up
to 8 slow touches. A good home takes as long as before. If 5 touches agree with each other but not with the stored
phase (a new motor, a moved pulley), the new phase is stored. If they never agree, homing ends as it did before, with
`homing X: touches differ` on the serial line. 0.9° motors are now lined up as well; before, most were not.

On an MK3S with 0.9° motors, 21 homes on the old firmware stalled at three spots on X and two on Y, 0.08 mm (one full
motor step) apart. In the simulator, homes from such spots end at the same place.

Status: sim only (MK404, both motor types, with the stall spots and slips seen on the printer).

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
