; PINDA temperature calibration (ci/sim_tests.py, runs *_tcal): M861 ! stores the factory table,
; G75 prints the Z shift in steps for 40 to 110 C. G80 computes one such value at every probed
; point when the calibration is on: the values must stay as they were, in far less stack.
M861 !
G75
