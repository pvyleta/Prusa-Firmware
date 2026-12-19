// MZV frequency from a resonance sweep, see res_fit.h.
#include "res_fit.h"
#if defined(FTS_EXCITE) || defined(FTS_STANDALONE)
#include <math.h>
#ifdef __AVR__
#include <avr/pgmspace.h>
#else
#define PROGMEM
#define pgm_read_byte(p) (*(p))
#endif
#include "resonance.h"

// What an MZV shaper (damping 0.1) made for 100 Hz leaves of a vibration at r * 100 Hz (255 = all),
// r = 2^((k - FIT_R0) / FIT_OCT) from 1/32 to 8, for the damping ratios Klipper tests with (0.075,
// 0.1, 0.15). It depends only on r, so the same table serves every frequency. Made by
// prototype/adxl345/host/gen_mzv.c (Klipper's shaper_defs.py in double precision).
#define FIT_OCT 12
#define FIT_N (8 * FIT_OCT + 1)
#define FIT_R0 (5 * FIT_OCT) // index of r = 1
#define FIT_Z 3
static const uint8_t fit_mzv[FIT_Z][FIT_N] PROGMEM = {
    {253,253,253,253,252,252,252,252,251,251,251,251,250,250,249,249,
     249,248,247,247,246,245,244,243,242,241,240,239,237,236,234,232,
     230,227,225,222,219,215,212,207,203,198,192,187,180,173,165,157,
     148,138,128,117,105,93,80,67,53,40,26,14,5,12,21,28,
     33,34,31,24,13,6,25,49,75,101,126,146,157,159,148,126,
     94,58,29,25,29,26,40,74,104,112,93,58,36,35,46,75,
     88},
    {252,252,252,252,252,251,251,251,251,250,250,250,249,249,248,248,
     247,247,246,245,244,244,243,242,240,239,238,236,235,233,231,229,
     227,224,222,219,215,212,208,204,199,194,188,182,176,168,161,152,
     143,134,123,113,101,89,77,64,50,37,24,12,0,11,19,26,
     31,32,29,24,15,12,25,46,68,91,112,129,139,139,130,111,
     85,57,35,30,32,32,44,67,89,95,82,59,43,41,49,67,
     76},
    {251,251,251,251,250,250,250,249,249,249,248,248,247,247,246,245,
     245,244,243,242,241,240,239,238,237,235,234,232,230,228,226,224,
     221,218,215,212,209,205,201,196,191,186,180,174,167,160,152,144,
     135,126,116,105,94,83,71,59,47,35,24,14,9,13,19,25,
     28,29,28,25,21,22,30,44,60,77,93,105,112,112,106,93,
     75,58,45,39,38,41,49,61,72,76,70,59,51,49,54,61,
     64},
};
// Klipper's smoothing (_get_shaper_smoothing, 5000 mm/s^2, square corner velocity 5 mm/s) of the
// MZV made for f: max(C0 u + C1 u^2, C2 u^2), u = 100 Hz / f (gen_mzv.c)
#define FIT_C0 8.390336e-03f
#define FIT_C1 1.517017e-02f
#define FIT_C2 2.036708e-02f
// Klipper's range of MZV frequencies
#define FIT_FMIN 23
#define FIT_FMAX 150
#define FIT_L(f) ((int16_t)lroundf((FIT_OCT * 256 / 0.69314718f) * logf(f)))

// Vibrations left by the MZV at 2^(l / (FIT_OCT * 256)) Hz, in 1/65536: the worst damping of
// sum(max(V p - thr, 0)) / sum(max(p - thr, 0)), p normalised to 65535 at the peak (Klipper's
// _estimate_remaining_vibrations: a shaper reduces vibrations at most 20 times).
static uint16_t fit_vibr(const uint16_t *p, uint8_t np, int16_t l, const int16_t *lf)
{
    const uint16_t thr = 65535 / 20;
    uint32_t all = 0, rem[FIT_Z] = { 0, 0, 0 };
    for (uint8_t i = 0; i < np; ++i) {
        if (p[i] <= thr) continue;
        all += p[i] - thr;
        int16_t x = lf[i] - l + FIT_R0 * 256;
        if (x < 0) x = 0; else if (x > (FIT_N - 1) * 256 - 1) x = (FIT_N - 1) * 256 - 1;
        const uint8_t k = (uint8_t)(x >> 8), fr = (uint8_t)x;
        for (uint8_t z = 0; z < FIT_Z; ++z) {
            const uint8_t v0 = pgm_read_byte(&fit_mzv[z][k]), v1 = pgm_read_byte(&fit_mzv[z][k + 1]);
            const uint8_t v = v0 + (int8_t)(((int16_t)(v1 - v0) * fr) >> 8);
            const uint16_t q = (uint16_t)(((uint32_t)p[i] * v) >> 8);
            if (q > thr) rem[z] += q - thr;
        }
    }
    uint32_t m = rem[0];
    for (uint8_t z = 1; z < FIT_Z; ++z) if (rem[z] > m) m = rem[z];
    return all ? (uint16_t)((m << 8) / (all >> 8 | 1)) : 0;
}

// Klipper's normalize_to_frequencies: the sweep shakes with accel_per_hz * f, so the measured power
// is divided by f + 0.1 (without it the top of the sweep counts too much and the fit reads high:
// 69.9 Hz instead of 56 Hz on a real MK3S X axis), and below 10 Hz it is rolled off as noise.
static float fit_pow(uint16_t a, uint8_t i)
{
    const float f = RES_F_MIN + RES_F_OFS_HZ + 0.1f + i;
    float w = (float)a * a / f;
    if (f < 10.1f) { const float q = 10 / f; w *= expf(1 - q * q); }
    return w;
}

// The log table lives in the caller's frame: the AVR reaches only 63 bytes of a stack frame
// directly, so with it here every other local would cost extra instructions.
static void __attribute__((noinline)) fit_mzv_freq(uint16_t *p, uint8_t np, res_fit_t *r, int16_t *lf)
{
    // power per frequency, normalised to 65535 at the peak
    float pmax = 1e-9f;
    for (uint8_t i = 0; i < np; ++i) { const float w = fit_pow(p[i], i); if (w > pmax) pmax = w; }
    const float k = 65535 / pmax;
    for (uint8_t i = 0; i < np; ++i) {
        const float q = fit_pow(p[i], i) * k;
        p[i] = q >= 65535 ? 65535 : (uint16_t)q;
        lf[i] = FIT_L(RES_F_MIN + RES_F_OFS_HZ + i);
    }
    // candidates 1/48 octave apart (1.5 %), Klipper: the frequency with the fewest vibrations, then
    // the one with the best score (smoothing * (v^1.5 + 0.2 v + 0.01)) among those within
    // 10 % + 0.0005 of that
    const int16_t lmin = FIT_L(FIT_FMIN), lmax = FIT_L(FIT_FMAX);
    uint16_t best = 65535;
    for (int16_t l = lmin; l <= lmax; l += 64) { const uint16_t v = fit_vibr(p, np, l, lf); if (v < best) best = v; }
    const uint16_t lim = best + best / 10 + 33;
    float score = 1e9f, f = FIT_FMIN;
    for (int16_t l = lmin; l <= lmax; l += 64, f *= 1.01454533f) { // 2^(1/48)
        const uint16_t v = fit_vibr(p, np, l, lf);
        if (v >= lim) continue;
        const float u = 100 / f, b = v * (1.f / 65536);
        const float o90 = u * (FIT_C0 + u * FIT_C1), o180 = u * u * FIT_C2;
        const float sm = o90 > o180 ? o90 : o180;
        const float sc = sm * (b * sqrtf(b) + 0.2f * b + 0.01f);
        if (sc < score) { score = sc; r->smooth = sm; r->freq10 = (uint16_t)(f * 10 + 0.5f); r->vibr = (uint8_t)((v * 100L + 32768) >> 16); }
    }
}

void res_fit(uint16_t *amp, uint8_t np, res_fit_t *fit)
{
    int16_t lf[RES_POINTS]; // 12 * 256 * log2(f) of the sweep's frequencies
    fit_mzv_freq(amp, np > RES_POINTS ? RES_POINTS : np, fit, lf); // amp in place: the power
}
#endif
