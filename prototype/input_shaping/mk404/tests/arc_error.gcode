; Issue 152: G2/G3 piece length from a chord error limit (M214 E, default 0.005 mm). The pieces follow the radius:
; long on large arcs (fewer moves a second for the main loop), short on small ones (closer to the circle).
; ci/sim_tests.py reads the step trace, split by the G4 pauses into four groups:
;  1. two r = 60 circles at 200 mm/s with E (1.67 mm pieces, 120 a second: the CPU guard, 0.006 mm from the circle)
;  2. the same with M214 E0, the stock rules (1 mm pieces, 200 a second)
;  3. four r = 2.5 circles at 30 mm/s with E (0.32 mm pieces, 0.005 mm from the circle)
;  4. the same with M214 E0 (0.79 mm pieces, 0.031 mm from the circle)
; and checks that 1 is faster than 2, that 3 stays closer to the circle than 4, and the end position.
M83
M302 S0
G28 W
G1 Z20 F720
G1 X95 Y105 F6000
M400
M960
;TRACE
G4 P200
G2 X95 Y105 I60 J0 E15 F12000
G2 X95 Y105 I60 J0 E15 F12000
M400
G4 P300
M214 E0
G2 X95 Y105 I60 J0 E15 F12000
G2 X95 Y105 I60 J0 E15 F12000
M400
G4 P300
M214 E0.005
G2 X95 Y105 I2.5 J0 E0.6 F1800
G2 X95 Y105 I2.5 J0 E0.6 F1800
G2 X95 Y105 I2.5 J0 E0.6 F1800
G2 X95 Y105 I2.5 J0 E0.6 F1800
M400
G4 P300
M214 E0
G2 X95 Y105 I2.5 J0 E0.6 F1800
G2 X95 Y105 I2.5 J0 E0.6 F1800
G2 X95 Y105 I2.5 J0 E0.6 F1800
G2 X95 Y105 I2.5 J0 E0.6 F1800
M400
G4 P300
M960
