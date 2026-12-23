; Issue 126: fast travel. M203 X300 Y300: the FTS_STEPPER builds take it (NORMAL_MAX_FEEDRATE_XY 300),
; stock caps it at 200. Long passes at F18000 (300 mm/s = 30 kHz at 100 steps/mm, stock motors at
; 16 microsteps as on a 0.9 degree motor at 8) on X, Y and the diagonal, M960 after them (the event
; builds report time line shifts there). ci/sim_tests.py checks the M203 cap, the top speed in the
; step trace, that every pass reaches its end (M400 after each: the shaper's tail ends at the stop) (same extent and net steps as stock) and the tick.
M201 X4000 Y3000
M204 P4000 T4000
M203 X300 Y300
G28 W
G1 Z5 F720
G1 X10 Y10 F6000
M400
M960
;TRACE
G1 X240 F18000
M400
G1 X10
M400
G1 Y200
M400
G1 Y10
M400
G1 X240 Y200
M400
G1 X10 Y10
M400
G1 X240 Y10
M400
G1 X10 Y200
M400
G1 X10 Y10
M400
M960
M503
