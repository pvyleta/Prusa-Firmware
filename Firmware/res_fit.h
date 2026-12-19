// MZV input shaper frequency from a resonance sweep (issue #88): Klipper's method
// (shaper_calibrate.py, fit_shaper) for the MZV shaper only, in fixed point.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t freq10;  // MZV frequency, 0.1 Hz
    uint8_t  vibr;    // vibrations left with it, % of those above 1/20 of the peak (worst damping)
    float    smooth;  // smoothing in mm at 5000 mm/s^2 (Klipper's measure)
} res_fit_t;

// amp[i]: response at RES_F_MIN + i Hz (+ RES_F_OFS_HZ, res_sweep()), np of them; overwritten (power
// normalised to 65535 at the peak). Takes ~2 s. Stack (gcc 15, daily build, frames from the
// prologues incl. saved registers and return address): res_fit 283 B (the 262 B log table),
// fit_mzv_freq 35 B, fit_vibr 37 B, on top of gcode_M957 110 B and process_commands 88 B:
// ~550 B below the main loop, while 1,372 B are left above the static RAM (6,820 B).
void res_fit(uint16_t *amp, uint8_t np, res_fit_t *fit);

#ifdef __cplusplus
}
#endif
