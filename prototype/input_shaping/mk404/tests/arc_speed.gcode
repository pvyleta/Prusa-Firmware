; Issue 131: arcs of short moves at speed. G2 splits a circle into 1 mm moves (stock rules: M214 E0 in the run setup); at 150 mm/s that is
; 150 new moves a second, and when the main loop cannot plan them that fast the queue runs low and
; the planner stretches the moves (SLOWDOWN), so the circle takes longer than commanded. Five r = 30
; circles at F9000 with E (cold extrusion allowed): ci/sim_tests.py times them in the step trace
; and checks the end position.
M83
M302 S0
G28 W
G1 Z20 F720
G1 X95 Y105 F6000
M400
M960
;TRACE
G4 P200
G2 X95 Y105 I30 J0 E9.4 F9000
G2 X95 Y105 I30 J0 E9.4 F9000
G2 X95 Y105 I30 J0 E9.4 F9000
G2 X95 Y105 I30 J0 E9.4 F9000
G2 X95 Y105 I30 J0 E9.4 F9000
M400
G4 P300
M960
