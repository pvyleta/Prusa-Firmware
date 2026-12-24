; Object cancel and G92 with absolute E (M82, FTS_STEPPER builds). ci/sim_tests.py checks that the skipped E is
; not extruded later (5 mm of filament in all) and that the motor's E is the G-code's at each M114.
M302 S0
G28 W
G1 Z0.3 F1000
M82
G92 E0
M486 P1
G1 X60 Y60 F9000
;TRACE
M486 S0
G1 X120 Y60 E2 F2400
G1 X120 Y80 E3
; skipped while the two moves above are still queued
M486 S1
G1 X200 Y80 E9
M400
M114
; a reset, then a skipped move, then a printed one: 1 mm, not 11 mm
G92 E0
G1 X200 Y90 E10
M486 S2
G1 X120 Y100 E11 F2400
M400
M114
; a reset, then another E without a move between them: 1 mm, not 6 mm
G92 E0
G92 E5
G1 X100 Y100 E6 F2400
M486 S-1
M400
M114
