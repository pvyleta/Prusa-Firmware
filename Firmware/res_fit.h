// Input shaper choice from a resonance sweep (issue #88): Klipper's method (shaper_calibrate.py,
// fit_shaper and find_best_shaper) on the response from res_sweep(), in fixed point.
#pragma once
#include <stdint.h>
#include "fts_shapers.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t freq10;  // chosen frequency, 0.1 Hz
    uint8_t  vibr;    // vibrations left with it, % of those above 1/20 of the peak (worst damping)
    float    smooth;  // smoothing in mm at 5000 mm/s^2 (Klipper's measure)
    float    score;   // Klipper's score: smoothing * (v^1.5 + 0.2 v + 0.01), lower is better
} res_fit_t;

// amp[i]: response at RES_F_MIN + i Hz (res_sweep()), npoints of them; overwritten (power
// normalised to 65535 at the peak). Fits each shaper type t
// (FTS_SHAPER_ZV..FTS_SHAPER_3HUMP_EI) and stores the result in fit[t - 1]. Takes ~10 s.
void res_fit(uint16_t *amp, uint8_t npoints, res_fit_t fit[FTS_SHAPER_LAST]);

// One shaper type for both axes (the firmware has one type): Klipper's rule on the sum of both
// axes' scores and smoothing. Returns the type.
uint8_t res_pick(const res_fit_t fx[FTS_SHAPER_LAST], const res_fit_t fy[FTS_SHAPER_LAST]);

#ifdef __cplusplus
}
#endif
