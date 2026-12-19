// Shaper definitions -> integer FIR taps for fts_core. Runs at configuration time only.
#ifndef FTS_SHAPERS_H
#define FTS_SHAPERS_H
#include "fts_core.h"
#ifdef __cplusplus
extern "C" {
#endif

enum {
    FTS_SHAPER_NONE = 0,
    FTS_SHAPER_ZV,
    FTS_SHAPER_MZV,
    FTS_SHAPER_ZVD,
    FTS_SHAPER_EI,
    FTS_SHAPER_2HUMP_EI,
    FTS_SHAPER_3HUMP_EI,
    FTS_SHAPER_LAST = FTS_SHAPER_3HUMP_EI,
};

// Shaper frequencies that M593, the menu and the EEPROM accept, in Hz (0 = no shaper).
#define FTS_SHAPER_FREQ_MIN 5
#define FTS_SHAPER_FREQ_MAX 500

// Computes the taps for all four axes: X and Y get their shaper, and every axis is aligned to
// one common delay so that X, Y, Z and E stay in step with each other.
// zeta: damping ratio (0.1 is the usual default). Returns 0 if a shaper does not fit into the
// delay line (frequency too low), in which case out[] is set to pass-through.
uint8_t fts_compute_taps(uint8_t type_x, float freq_x, uint8_t type_y, float freq_y, float zeta,
                         fts_taps_t out[FTS_NUM_AXIS]);

#if defined(FTS_EXCITE) || defined(FTS_STANDALONE)
// The shaper's pulses (as Klipper's shaper_defs.py): amplitudes a[] (sum 1) at times t[] in ticks
// (ms) from the first. Returns their number (1..5; 1 for no shaper).
uint8_t fts_shaper_pulses(uint8_t type, float freq, float zeta, float a[5], float t[5]);
#endif

#ifdef __cplusplus
}
#endif
#endif
