; Tone cancelling (M594 Y C150 D11 R1) on Y at constant speeds, for the step timing analysis (tone.py).
; MK404 at 8 microsteps has 50 steps/mm, half of the printer's 100: 40, 60 and 100 mm/s here
; are the step rates of 20, 30 and 50 mm/s on the printer (2, 3 and 5 kHz).
M201 X2500 Y2500
M204 P2500 T2500
G28 W
M350 X8 Y8
G1 X100 Y10 Z5 F6000
M400
M594 Y C150 D11 R1
;TRACE
G1 Y190 F2400
G4 P300
G1 Y10 F3600
G4 P300
G1 Y190 F6000
