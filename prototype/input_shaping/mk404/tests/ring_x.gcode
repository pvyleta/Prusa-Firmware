; One fast X move, to look at the ringing it leaves behind.
M201 X2500 Y2500
M204 P2500 T2500
G28 W
G1 X20 Y100 Z5 F6000
M400
;TRACE
G1 X80 F9000
