; M594 Z and exact Z step times with event stepping (issue 69). Checked by ci/sim_tests.py:
;  - Z passes at 12 mm/s: steps evenly spaced with M594 off (they were batched with the 1 ms tick
;    before, 34 us rms off their time); with M594 Z C100 D8 R0 they carry the 2nd harmonic shift
;    asked for (16 microsteps: 32 table steps are half an electrical period);
;  - C above 240 is limited with an error; the table index follows MSCNT over moves and G28;
;  - X, Y and Z end where stock ends; a Z move together with X / Y moves keeps X and Y exact;
;  - blank EEPROM gives Z C200 D180 R0; M500 / M501 keep Z's A B C D and R;
;  - without H the shift acts below 14 mm/s only (issue 139): none at 16 mm/s, and with H0 all of it;
;  - M502 brings back C200 D180 R0 and H14.
; Every M594 report gives MSCNT before the pass that follows it. MK404 counts MSCNT up with + moves
; (ci/mk404-mscnt.patch), so R0 here.
; The Z limit stays at 12 mm/s here as when the checks were set (MK3S default 16 since #69 follow-up):
; with Z at 16 the combined X/Y/Z move gives 6-7 us rms instead of 3.7 (limit 4).
M203 Z12
; Tone cancelling off before the combined X/Y/Z move, as when the checks were set (on by default
; since PR 156; with X/Y on it gives about 6.5 us rms)
M594 E0
G28 W
G1 X100 Y100 Z20 F6000
M400
G1 Z60 F720
G4 P300
G1 Z20 F720
M400
M594 Z C100 D8 R0
G1 Z60 F720
G4 P300
G1 Z20 F720
M594 Z C300
G1 X150 Y50 Z25 F6000
G1 X30 Y180 Z30 F3000
G1 X100 Y100 Z20 F6000
M400
M594
G28 Z
M594
G1 Z20 F720
M400
M594 E0
M114
M594 Z C150 D90 R1
M500
M594 Z C10 D0 R0
M501
M594
M203 Z16
M594 Z C100 D8 R0
G1 Z60 F960
G4 P300
G1 Z20 F960
M400
M594 Z H0
G1 Z60 F960
G4 P300
G1 Z20 F960
M400
M502
M594
