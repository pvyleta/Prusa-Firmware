; Tone cancelling on stock 1.8 degree motors: X and Y at 16 microsteps (MK404's motors and the
; firmware's default), where 32 steps of the M594 table are half an electrical period. Checked by
; ci/sim_tests.py:
;  - M594 A is refused at 16 microsteps (the 1st harmonic needs a whole period), C and D are used;
;    C above 200 (a shift over 0.4 step) is limited to 200 with an error;
;  - the Y step times of a constant speed pass carry the 2nd harmonic shift M594 asks for, and in
;    the motor's electrical angle (MSCNT) it is the same shift as in a pass at 8 microsteps
;    (A and C are in 1/1000 of 1/32 electrical period at either resolution); off: no shift;
;  - the table index follows MSCNT over moves and G28 X Y at 16 microsteps.
; Every M594 report gives MSCNT before the pass that follows it. MK404 counts MSCNT up with + moves
; (ci/mk404-mscnt.patch), so R0 here.
M201 X2500 Y2500
M204 P2500 T2500
G28 W
G1 X100 Y10 Z5 F6000
M400
M594 X C99 D171 R0
M594 Y A50 C100 D8 R0
G1 Y190 F3000
G4 P300
G1 Y10 F6000
M594 E0
G1 Y190 F3000
G4 P300
G1 Y10 F6000
M594 E1
G1 X153.3 Y61.7 F6000
M400
M594
G28 X Y
M594
G1 X121.1 Y83.9 F6000
M400
M594
G1 Y10 F6000
M350 Y8
M594 Y A0 C100 D8 R0
G1 Y190 F3000
G4 P300
M594
M350 Y16
M594 Y C300 D8 R0
