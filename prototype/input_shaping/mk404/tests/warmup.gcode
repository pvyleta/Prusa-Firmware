; Heat-up from a cold printer, as the stock PrusaSlicer MK3S start G-code does it (stock_profile.gcode,
; 0.20mm SPEED, Prusament PLA). sim_tests.py prints it from the SD card on a cold printer; the profile
; prints themselves start warm (MK404 Heater_*::SetTemp) to save the 2.5 minutes of simulated heat-up.
M104 S215 ; set extruder temp
M140 S60 ; set bed temp
M190 S60 ; wait for bed temp
M109 S215 ; wait for extruder temp
G28 W ; home all without mesh bed level
M105
M104 S0 ; turn off temperature
M140 S0 ; turn off heatbed
