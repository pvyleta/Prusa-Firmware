; Issue 27: M594 must survive homing. Homing ends with steps the firmware sends to the driver
; directly (tmc2130_goto_step / tmc2130_do_steps), which the stepper does not count; before the
; fix the table index then no longer matched the motor's electrical angle and M594 had to be sent
; again. Every M594 report gives the index the stepper is at (I) and the one MSCNT gives (E);
; ci/sim_tests.py checks that they agree on both axes after moves and after G28 X Y. MK404 counts
; MSCNT up with + moves on both axes (ci/mk404-mscnt.patch), so both use R0 here (the printer's Y needs R1).
G28 W
M350 X8 Y8
G1 X100 Y100 Z5 F6000
M400
M594 X A0 B0 C99 D171 R0
M594 Y A0 B0 C100 D8 R0
G1 X153.3 Y61.7 F6000
M400
M594
G28 X Y
M594
G1 X121.1 Y83.9 F6000
M400
M594
G28 X
G1 X57.7 Y140.2 F9000
M400
M594
