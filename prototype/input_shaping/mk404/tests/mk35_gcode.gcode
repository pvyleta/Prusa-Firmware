; G-code from Prusa's stock MK3.5 printer profile (FTS_STEPPER builds), start and end G-code without
; heating. ci/sim_tests.py checks: no command unknown, no model / G-code level / firmware prompt
; (a prompt waits for the knob, so the run would not finish), plain G28 does not level the whole
; bed, G29 A runs one G80 over the union of the M555 print area and the purge area, the
; Buddy-style M593 lines of the end G-code leave the shaper as set, and a later plain G28 (a host
; print's end leaves no trace; first layer calibration sends one) levels the whole bed again.
M960 T2 X50 Y40
M17
M862.1 P0.4 A0 F0
M862.3 P "MK3.5"
M862.3 P "MK3"
M862.5 P2
M862.6 P"Input shaper"
M115 U8.0.0+17068
M555 X20 Y30 W60 H40
G90
M83
;TRACE
G28
G29 P1
G29 P1 X0 Y-4 W51 H10 C
G29 P3.2
G29 P3.13
G29 A
G81
G0 X0 Y-4 Z15 F4800
M572 S0
M593 X T2 F0
M593 Y T2 F0
M960
M84 X Y E
G28
G81
