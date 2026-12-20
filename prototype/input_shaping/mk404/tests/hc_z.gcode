; FTS_Z_EXACT test build (issue 69): Z on compare A with M594 Z. Checks: Z passes at 12 mm/s with
; C100 carry the 2nd harmonic shift M594 asks for, off gives none; Z, X and Y end where stock does
; (X now batched in compare B). MK404 counts MSCNT up with + moves: R0.
G28 W
G1 X100 Y100 Z20 F6000
M400
M594 Z C100 D8 R0
G1 Z60 F720
G4 P300
G1 Z20 F720
M594 E0
G1 Z60 F720
G4 P300
G1 Z20 F720
M594 E1
G1 X150 Y50 Z25 F6000
G1 X30 Y180 Z30 F3000
G1 X100 Y100 Z20 F6000
M400
M594
M114
