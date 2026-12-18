; print moves, homing in between, print moves: the two stepper paths hand over twice
G28 W
G1 X60 Y60 Z5 F6000
;TRACE
G1 X120 Y60 F9000
G1 X120 Y120 F9000
G28 X Y
G1 X60 Y60 F9000
G1 X120 Y90 F9000
G28 W
G1 X100 Y100 Z2 F6000
