; G80 7x7 mesh bed levelling. With a shaper on X and Y the FTS build moves between the probe
; points shaped, faster (200 mm/s, 3000 mm/s^2) and lifts Z during the move; the probing itself
; is the stock code on the stock interrupt. The Z jitter bytes are set by the test (Z calibrated).
G28 W
;TRACE
G80 N7
G81
