; Pressure advance and acceleration: stock linear advance caps a move's acceleration at max E jerk / (K * e/D)
; (here 4.5 / (0.05 * 0.5) = 180 mm/s^2); the shaped stepper smooths the advance (M572 W, 40 ms) and keeps
; the full acceleration, unless M572 W0 turns the smoothing off. ci/sim_tests.py reads the step trace, split by
; the G4 pauses into three groups (K0, K0.05, K0.05 with M572 W0: the same two 100 mm moves with e/D 0.5) and
; compares their times.
M83
M302 S0
G28 W
G1 Z20 F720
G1 X20 Y105 F6000
M400
;TRACE
G4 P200
M900 K0
G1 X120 E50 F6000
G1 X20 E50 F6000
M400
G4 P300
M900 K0.05
G1 X120 E50 F6000
G1 X20 E50 F6000
M400
G4 P300
M572 W0
G1 X120 E50 F6000
G1 X20 E50 F6000
M400
G4 P300
M572 W0.04
M900 K0
