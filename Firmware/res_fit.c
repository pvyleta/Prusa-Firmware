// Input shaper choice from a resonance sweep, see res_fit.h.
#include "res_fit.h"
#if defined(FTS_EXCITE) || defined(FTS_STANDALONE)
#include <math.h>
#include <string.h>
#ifdef __AVR__
#include <avr/pgmspace.h>
#else
#define PROGMEM
#define pgm_read_byte(p) (*(p))
#define pgm_read_float(p) (*(p))
#endif
#include "resonance.h"

// What a shaper leaves of a vibration depends only on r = f / f_shaper and the damping: tables
// over r from 1/32 to 8, 12 points per octave, one per damping ratio Klipper tests with.
#define FIT_OCT 12
#define FIT_N (8 * FIT_OCT + 1)
#define FIT_R0 (5 * FIT_OCT) // index of r = 1
#define FIT_Z 3
static float fit_zeta(uint8_t z) { return z == 0 ? 0.075f : z == 1 ? 0.1f : 0.15f; }
// Klipper's lowest frequency per shaper type (shaper_defs.py), and its highest for all
static const uint8_t fit_fmin[FTS_SHAPER_LAST] PROGMEM = { 21, 23, 29, 29, 39, 48 };
#define FIT_FMAX 150

// The big arrays live in the caller's frame: the AVR reaches only 63 bytes of a stack frame
// directly, so with them here every other local would cost extra instructions.
typedef struct {
    int16_t lf[RES_POINTS];   // 12 * 256 * log2(f) of the sweep's frequencies
    uint8_t v[FIT_Z][FIT_N];  // fit_table()
} fit_buf_t;
#define FIT_F0 100

// Klipper's smoothing (_get_shaper_smoothing, 5000 mm/s^2, square corner velocity 5 mm/s) of the
// shaper made for f is max(c0 u + c1 u^2, c2 u^2) with u = FIT_F0 / f, per type (damping 0.1):
// c0 = sqrt(2) 5 sum(a dt), c1 = sqrt(2) 2500 sum(a dt^2) over the pulses after the centre,
// c2 = 2500 sum(a dt^2) over all, dt in s from the centre (computed from fts_shaper_pulses()).
static const float fit_smooth[FTS_SHAPER_LAST][3] PROGMEM = {
    { 8.665589e-03f, 1.259109e-02f, 1.539592e-02f },
    { 8.390336e-03f, 1.517017e-02f, 2.036708e-02f },
    { 1.002238e-02f, 2.230688e-02f, 3.079183e-02f },
    { 1.041557e-02f, 2.368277e-02f, 3.221277e-02f },
    { 1.368964e-02f, 4.183785e-02f, 5.396268e-02f },
    { 1.725583e-02f, 6.324540e-02f, 8.195262e-02f },
};

// What a shaper made for FIT_F0 leaves of a vibration at r * FIT_F0 (255 = all), r = 2^((k - FIT_R0)
// / FIT_OCT).
static void __attribute__((noinline)) fit_table(uint8_t type, fit_buf_t *b)
{
    float a[5], t[5];
    const uint8_t n = fts_shaper_pulses(type, FIT_F0, 0.1f, a, t);
    for (uint8_t z = 0; z < FIT_Z; ++z) {
        const float zz = fit_zeta(z), dz = sqrtf(1 - zz * zz);
        float w = 2 * (float)M_PI * FIT_F0 / 32 * t[1] * 0.001f; // per pulse spacing, r = 1/32
        for (uint8_t k = 0; k < FIT_N; ++k, w *= 1.05946309f) { // 2^(1/12)
            // evenly spaced pulses: sum a[i] exp(-d (t[n-1] - t[i])) exp(j wd t[i])
            // = exp(-d t[n-1]) * sum a[i] g^i with g = exp((d + j wd) dt), by Horner
            const float e = expf(zz * w), gr = e * cosf(w * dz), gi = e * sinf(w * dz);
            float c = a[n - 1], s = 0, m = 1.f / 255;
            for (int8_t i = n - 2; i >= 0; --i) {
                const float cc = c * gr - s * gi + a[i];
                s = c * gi + s * gr;
                c = cc;
                m *= e;
            }
            const float r = sqrtf(s * s + c * c) / m;
            b->v[z][k] = (uint8_t)(r > 254.5f ? 255 : r + 0.5f);
        }
    }
}

// Vibrations left by the shaper at 2^(l / (FIT_OCT * 256)) Hz, in 1/65536: the worst damping of
// sum(max(V p - thr, 0)) / sum(max(p - thr, 0)), p normalised to 65535 at the peak.
static uint16_t fit_vibr(const uint16_t *p, uint8_t np, int16_t l, const fit_buf_t *b)
{
    const uint16_t thr = 65535 / 20; // a shaper reduces vibrations at most 20 times (Klipper)
    uint32_t all = 0, rem[FIT_Z] = { 0, 0, 0 };
    for (uint8_t i = 0; i < np; ++i) {
        if (p[i] <= thr) continue;
        all += p[i] - thr;
        int16_t x = b->lf[i] - l + FIT_R0 * 256;
        if (x < 0) x = 0; else if (x > (FIT_N - 1) * 256 - 1) x = (FIT_N - 1) * 256 - 1;
        const uint8_t k = (uint8_t)(x >> 8), fr = (uint8_t)x;
        for (uint8_t z = 0; z < FIT_Z; ++z) {
            const uint8_t *v = &b->v[z][k];
            const uint8_t vv = v[0] + (int8_t)(((int16_t)(v[1] - v[0]) * fr) >> 8);
            const uint16_t q = (uint16_t)(((uint32_t)p[i] * vv) >> 8);
            if (q > thr) rem[z] += q - thr;
        }
    }
    uint32_t m = rem[0];
    for (uint8_t z = 1; z < FIT_Z; ++z) if (rem[z] > m) m = rem[z];
    return all ? (uint16_t)((m << 8) / (all >> 8 | 1)) : 0;
}

#define FIT_L(f) ((int16_t)lroundf((FIT_OCT * 256 / 0.69314718f) * logf(f)))

static void __attribute__((noinline)) fit_all(uint16_t *p, uint8_t np, res_fit_t *fit, fit_buf_t *buf)
{
    // power, normalised to the peak
    uint16_t amax = 1;
    for (uint8_t i = 0; i < np; ++i) if (p[i] > amax) amax = p[i];
    for (uint8_t i = 0; i < np; ++i) {
        const uint16_t q = (uint16_t)(((uint32_t)p[i] << 15) / amax);
        const uint32_t pp = ((uint32_t)q * q) >> 14;
        p[i] = pp > 65535 ? 65535 : (uint16_t)pp;
        buf->lf[i] = FIT_L(RES_F_MIN + RES_F_OFS_HZ + i);
    }
    // candidates on the table's grid, 4 per table step (1/48 octave, 1.5 %), up to FIT_FMAX
    const int16_t lmax = FIT_L(FIT_FMAX);
    for (uint8_t type = 1; type <= FTS_SHAPER_LAST; ++type) {
        res_fit_t *r = &fit[type - 1];
        const int16_t lmin = FIT_L(pgm_read_byte(&fit_fmin[type - 1]));
        fit_table(type, buf);
        const float *c = fit_smooth[type - 1];
        const float c0 = pgm_read_float(c), c1 = pgm_read_float(c + 1), c2 = pgm_read_float(c + 2);
        // Klipper: the frequency with the fewest vibrations, then the one with the best score among
        // those within 10 % + 0.0005 of that
        uint16_t best = 65535;
        for (int16_t l = lmin; l <= lmax; l += 64) { const uint16_t v = fit_vibr(p, np, l, buf); if (v < best) best = v; }
        const uint16_t lim = best + best / 10 + 33;
        r->score = 1e9f;
        float f = expf(lmin * (0.69314718f / (FIT_OCT * 256)));
        for (int16_t l = lmin; l <= lmax; l += 64, f *= 1.01454533f) { // 2^(1/48)
            const uint16_t v = fit_vibr(p, np, l, buf);
            if (v >= lim) continue;
            const float u = FIT_F0 / f, b = v * (1.f / 65536);
            const float o90 = u * (c0 + u * c1), o180 = u * u * c2;
            const float sm = o90 > o180 ? o90 : o180;
            const float sc = sm * (b * sqrtf(b) + 0.2f * b + 0.01f);
            if (sc < r->score) { r->score = sc; r->smooth = sm; r->freq10 = (uint16_t)(f * 10 + 0.5f); r->vibr = (uint8_t)((v * 100L + 32768) >> 16); }
        }
    }
}

void res_fit(uint16_t *amp, uint8_t np, res_fit_t fit[FTS_SHAPER_LAST])
{
    fit_buf_t b; // ~550 B of stack
    fit_all(amp, np > RES_POINTS ? RES_POINTS : np, fit, &b); // amp in place: the power
}

uint8_t res_pick(const res_fit_t fx[FTS_SHAPER_LAST], const res_fit_t fy[FTS_SHAPER_LAST])
{
    uint8_t best = 1;
    float bs = fx[0].score + fy[0].score, bm = fx[0].smooth + fy[0].smooth;
    for (uint8_t i = 1; i < FTS_SHAPER_LAST; ++i) {
        const float s = fx[i].score + fy[i].score, m = fx[i].smooth + fy[i].smooth, q = bs / s;
        // Klipper: a shaper wins if its score is 20 % better, or 5 % better with 10 % less smoothing
        if (q > 1.2f || (q > 1.05f && bm > m * 1.1f)) { best = i + 1; bs = s; bm = m; }
    }
    return best;
}
#endif
