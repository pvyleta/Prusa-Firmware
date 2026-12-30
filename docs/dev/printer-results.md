# What was measured on the printer

Results that still hold, by topic, each with its date and where the detail is. One printer, the owner's MK3S with
0.9 degree OMC motors on X, Y and E; "sim" marks what was only seen in the simulator. Sound levels are relative dB
from one microphone position and compare only within a row. How to measure: [printer-bench.md](printer-bench.md).

## Motor sound and driver settings (2026-12-18 to 12-20, issues 13, 27, 67, 69)

- The stock stepper makes a tone at |fx - fy| on skewed diagonals (uneven steps of the slower axis). The new stepper
  removed it: a 40 mm/s skewed diagonal was 16.6 dB quieter. Single axes sound the same on both.
- What is left are the motors' electrical harmonics. Y is 9 to 14 dB louder than X; the Y structure amplifies 310 to
  375 Hz, so Y at 50 mm/s (2x tone) was by far the loudest speed.
- Tone cancelling with event stepping, Y, off to on: 50 mm/s -65.9 to -82.4 dB, 60 mm/s -72.7 to -83.3, 100 mm/s
  unchanged (its tone is 1x). X: 40 mm/s -79.0 to -83.7. The values X C99 D171 R0 and Y C100 D8 R1 agree once the
  mirrored direction is taken into account, which suggests they follow the motor type (two motors only).
- Linearity correction acts on the 4x tone only. Best value 20 with the stock algorithm, 25 with the constant-torque
  variant, same sound; 60 and above is louder than none.
- Chopper candidates all sounded within 1 to 2 dB. stealthChop on X/Y, rescored as heard on 2026-12-24, is quieter
  on 6 of 7 moves, but it switches crash detection off, so normal mode stays. The rescoring changed no setting.
- Y at 150 mm/s has a sharp 1875 Hz peak (the 4x motor tone, out of reach of tone cancelling); issue 67.
- Z: no lost steps and no clicking up to 28 mm/s (cold, empty bed). 12 mm/s was the loudest speed; at 16 the Z
  homing from 100 mm is 10 dB quieter and 1 s shorter. Mesh at Z 12 against 16: same within the repeat error.
- `M594 Z C200 D180` as heard (2026-12-25, issue 139): homing Z at 12 mm/s 0.42 times as loud as off, at 16 mm/s 1.14
  times. The PINDA height does not change.

## Crash detection and homing (issues 13, 239, 250)

- Crash detection with run currents X 22 / Y 24 missed every run into the end stop at threshold 0. X 22 at -5 caught 50
  and 80 mm/s, not 120; Y 24 at -3 missed 50 and caught 80, at -5 it caught both with false signals (before the 35 mm/s
  limit). With X 16 / Y 20 and thresholds X -5 / Y -3: X stopped 3 of 3 times (50 to 120 mm/s), Y 2 of 3 at 50, 1 of 3 at 80,
  none at 120. No false alarms in 5 minutes up to 200 mm/s. Below about 30 mm/s the same thresholds give false
  alarms on curves, so it starts at 35 mm/s. Never tested with a real collision in a print.
- Homing at the stock threshold 4 on 0.9 degree motors: the stall is reported late, the motor slips a varying
  number of electrical periods, and X home scattered by 0.9 mm (12 of 16 homes off by 0.3 mm or more). With X -1 /
  Y -3 (measured at 41.7 mm/s, the speed these motors home at): X 40 of 40 within 0.03 mm, Y 40 of 40 at the first
  touch (2026-12-24, cold). Not tested warm, after a crash or power panic, or on 1.8 degree motors.
- A home phase is learned only after repeated agreeing homes. With a phase half a period off stored by the first home, 6
  of 40 X homes ended 0.32 mm off; that the phase made the motor press deeper and slip is a reading of the logs
  (2026-12-24).
- Self-tuned homing at 62 mm/s (`HOMING_AUTOTUNE`, homing on the new stepper, issue 250), cold, 2026-12-25: three tunings gave
  X -3, -5, -5 and Y -6, -6, -6. X slips at 4 to 3 and is clean from 1 down to -8; Y slips at 4 to -3 and is clean from
  -4 to -8. Then X 40 of 40 within 0.03 mm, 34 at the first touch; Y 40 of 40, 39 at the first touch. Not tested warm,
  after a crash or power panic, or on 1.8 degree motors.
- Homing and probing on the new stepper (issue 201), 2026-12-24 and 12-25. Homing moves must run unshaped: shaped,
  Y stopped one period short in 30 of 40 homes; unshaped 0 of 20, first-touch times within 0.02 s of the stock
  stepper. Warm (bed 60, nozzle 170): same homes, meshes within 0.06 mm of cold; a dry print of 19 layers lost no
  steps; a crash at 120 mm/s was detected and recovered. On the build without the stock stepper, cold: selftest
  passed, Y 10 of 10 at the first touch, X edge within 0.02 mm, G80 7x7 72 s (stock stepper 66 to 70 s), M45 passed.

## Power panic (issues 201, 266)

- `FAST_POWER_PANIC` ([ADR 33](decisions/0033-a-power-panic-cuts-the-power-use-then-saves-to-the.md)), 2026-12-25, old silver
  Prusa supply, nozzle cold: cuts during X/Y moves, mesh leveling and moves with the bed at 60 C all recovered. Saved
  after 4 ms, power lasted 59 to 66 ms, bed height kept within 0.005 mm (table in issue 266). Not tested: a print with
  a hot nozzle and filament.
- Without it no recovery: the processor lived 57 ms when idle and about 20 to 25 ms with X/Y moving, and the stock save
  needs about 1 s when the EEPROM holds other values (sim with real EEPROM write times). Stock firmware was not run.

## Speed and acceleration (issues 126, 131)

- Travel at 200 / 250 / 300 mm/s with X 4000 / Y 3000 mm/s^2, cold: X position unchanged within 0.02 mm after 32
  passes each, no stall or crash on X or Y. Lost steps on Y were not measured.
- Circles from the SD card, tone cancelling, E and pressure advance on: G2 r30 at F9000 1.35 s a circle (1.76 s
  before the planner work), the same as without E: the firmware keeps up. Over USB the same test is slower.
- Acceleration to 2.5 times the stock limit at up to 200 mm/s on an empty cold bed lost no position.
- A real print on a hot bed after a day of printing shifted about 17 mm in Y, unnoticed by crash detection
  (2026-12-30, Y current 20, issue 315). Cause not proven: heat, bed drag or the nozzle catching the print.

## Input shaper (issues 15, 88)

- Calibration on the printer where it prints: X 49.4 Hz (sensor on the extruder, flat optimum 46 to 55 Hz over
  three runs), Y 47.3 Hz (sensor on the bed). Stored as MZV. On a wooden floor the peaks were messy and the fit
  read 61 to 76 Hz.
- A recording of Y with the sensor on the extruder measures the frame, not the bed.
- Never checked with a ringing print; the owner declined the ringing tower.

## Extrusion and heating

- Maximum flow into air, stock MK3S hotend: PETG at 240 C clean at 16 mm3/s, clicks at 20; PLA at 215 C clicks at
  20. The block dips 2 to 3 C and recovers, the heater stays below 72 %: the limit is melt rate, not heater power.
- Fan feed-forward at 215 C: largest temperature error after a fan step 4.4 to 2.2 C (0 to 100 %), 3.1 to 1.6 C
  (0 to 50 %). The printer needed about 0.75 of the model's prediction (issue 211).
- Bed PWM interrupt rewrite: no difference in heating sound, bed stable at 60 C (issue 79).
- Menu PID calibration started hot stopped with THERMAL RUNAWAY (stock behaviour); the fix cools first (issue 98,
  sim only).

## .bgcode conversion (issue 237)

- Fast 32 GB card: 5.28 MB in 85 s (reads 22.5, writes 24.3, computing 38.2), output CRC correct. A slow card:
  about 30 s per MB.
- Not tried on the printer: Cancel during a conversion, a real print of a converted file.

## Sim only, waiting for a printer check

Pressure advance on a real print (never checked), junction deviation corners,
arcs by chord error, crash and power panic resume point with pressure advance (issue 221), the M20 stack fix (issue
241), the power panic handler on an empty stack (issue 306), no file line run after a crash stop that came while the SD card was read (issue 311), language switch after flashing, the text and firmware mismatch screens, the hot-chamber stress run.
