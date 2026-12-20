; M486 object cancel (FTS_STEPPER builds). The object header as PrusaSlicer writes it with "Label objects:
; Firmware-specific" (the names hold a C, which must not cancel anything), then object 1 cancelled with P
; before it prints. ci/sim_tests.py checks that only objects 0 and 2 extrude (3.6 mm of filament) and that
; X never goes past object 0 (object 1 is a line and an arc at X 150-220).
M302 S0
G28 W
G1 Z0.3 F1000
M83
M486 S0
M486 ACube id:0 copy 0
M486 S-1
M486 S1
M486 AClip id:1 copy 0
M486 S-1
M486 S2
M486 ACone id:2 copy 0
M486 S-1
M486 P1
G1 X60 Y60 F9000
;TRACE
M486 S0
G1 X120 Y60 E2.4 F2400
G1 X120 Y80 E0.8
M486 S-1
M486 S1
G1 X150 Y150 F9000
G1 X200 Y150 E2.0 F2400
G2 X200 Y190 I0 J20 E3.0
M486 S-1
M486 S2
G1 X100 Y100 F9000
G1 X100 Y110 E0.4 F2400
M486 S-1
M400
