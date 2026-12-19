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

// remaining vibration amplitude (255 = all) of a shaper made at f0 for a vibration at r * f0
static void __attribute__((noinline)) fit_table(uint8_t type, uint8_t v[FIT_Z][FIT_N])
{
    float a[5], t[5];
    const float f0 = 100;
    const uint8_t n = fts_shaper_pulses(type, f0, 0.1f, a, t);
    for (uint8_t z = 0; z < FIT_Z; ++z)
        for (uint8_t k = 0; k < FIT_N; ++k) {
            const float w = 2 * (float)M_PI * f0 * expf((float)((int8_t)(k - FIT_R0)) * (0.69314718f / FIT_OCT)) * 0.001f; // per tick
            // the pulses are evenly spaced (t[i] = i * dt): sum a[i] exp(-d (t[n-1] - t[i])) exp(j wd t[i])
            // = exp(-d t[n-1]) * sum a[i] g^i with g = exp((d + j wd) dt), by Horner
            const float zz = fit_zeta(z), dt = t[1], e = expf(zz * w * dt), th = w * sqrtf(1 - zz * zz) * dt;
            const float gr = e * cosf(th), gi = e * sinf(th);
            float c = a[n - 1], s = 0, m = 1;
            for (int8_t i = n - 2; i >= 0; --i) {
                const float cc = c * gr - s * gi + a[i];
                s = c * gi + s * gr;
                c = cc;
                m *= e;
            }
            const float r = sqrtf(s * s + c * c) / m * 255;
            v[z][k] = (uint8_t)(r > 254.5f ? 255 : r + 0.5f);
        }
}

// Klipper's smoothing (_get_shaper_smoothing, accel 5000 mm/s^2, square corner velocity 5 mm/s)
static float fit_smoothing(uint8_t type, float f)
{
    float a[5], t[5];
    const uint8_t n = fts_shaper_pulses(type, f, 0.1f, a, t);
    float ts = 0;
    for (uint8_t i = 0; i < n; ++i) ts += a[i] * (t[i] *= 0.001f);
    float o90 = 0, o180 = 0;
    for (uint8_t i = 0; i < n; ++i) {
        const float dt = t[i] - ts;
        if (dt >= 0) o90 += a[i] * (5 + 2500 * dt) * dt;
        o180 += a[i] * 2500 * dt * dt;
    }
    o90 *= 1.41421356f;
    return o90 > o180 ? o90 : o180;
}

// Vibrations left by the shaper at f (in 1/2 Hz), as a fraction: the worst damping of
// sum(max(V p - thr, 0)) / sum(max(p - thr, 0)), p normalised to 65535 at the peak.
static float fit_vibr(const uint16_t *p, uint8_t np, const int16_t *lf, uint16_t f2, uint8_t v[FIT_Z][FIT_N])
{
    const uint16_t thr = 65535 / 20; // a shaper reduces vibrations at most 20 times (Klipper)
    const int16_t ls = (int16_t)lroundf((FIT_OCT * 256 / 0.69314718f) * logf(f2 * 0.5f));
    uint32_t all = 0, rem[FIT_Z] = { 0, 0, 0 };
    for (uint8_t i = 0; i < np; ++i) {
        if (p[i] <= thr) continue;
        all += p[i] - thr;
        int16_t x = lf[i] - ls + FIT_R0 * 256;
        if (x < 0) x = 0; else if (x > (FIT_N - 1) * 256 - 1) x = (FIT_N - 1) * 256 - 1;
        const uint8_t k = (uint8_t)(x >> 8), fr = (uint8_t)x;
        for (uint8_t z = 0; z < FIT_Z; ++z) {
            const uint8_t vv = v[z][k] + (int8_t)(((int16_t)(v[z][k + 1] - v[z][k]) * fr) >> 8);
            const uint16_t q = (uint16_t)(((uint32_t)p[i] * vv) >> 8);
            if (q > thr) rem[z] += q - thr;
        }
    }
    uint32_t m = rem[0];
    for (uint8_t z = 1; z < FIT_Z; ++z) if (rem[z] > m) m = rem[z];
    return all ? (float)m / all : 0;
}

// The big arrays live in the caller's frame: the AVR reaches only 63 bytes of a stack frame
// directly, so with them here every other local would cost extra instructions.
typedef struct {
    int16_t lf[RES_POINTS];   // 12 * 256 * log2(f)
    uint8_t v[FIT_Z][FIT_N];  // fit_table()
} fit_buf_t;

static void __attribute__((noinline)) fit_all(uint16_t *p, uint8_t np, res_fit_t *fit, fit_buf_t *buf)
{
    int16_t *lf = buf->lf;
    uint8_t (*v)[FIT_N] = buf->v;
    // power, normalised to the peak
    uint16_t amax = 1;
    for (uint8_t i = 0; i < np; ++i) if (p[i] > amax) amax = p[i];
    for (uint8_t i = 0; i < np; ++i) {
        const float x = (float)p[i] / amax;
        p[i] = (uint16_t)(x * x * 65535 + 0.5f);
        lf[i] = (int16_t)lroundf((FIT_OCT * 256 / 0.69314718f) * logf((float)(RES_F_MIN + i)));
    }
    for (uint8_t type = 1; type <= FTS_SHAPER_LAST; ++type) {
        res_fit_t *r = &fit[type - 1];
        const uint8_t fmin = pgm_read_byte(&fit_fmin[type - 1]);
        fit_table(type, v);
        // Klipper: the frequency with the fewest vibrations (from the top), then the one with the best
        // score (from the bottom) among those within 10 % + 0.0005 of that
        float best = 2;
        for (uint16_t f2 = 2 * FIT_FMAX; f2 >= 2 * fmin; --f2) {
            const float b = fit_vibr(p, np, lf, f2, v);
            if (b < best) best = b;
        }
        r->score = 1e9f;
        for (uint16_t f2 = 2 * fmin; f2 <= 2 * FIT_FMAX; ++f2) {
            const float b = fit_vibr(p, np, lf, f2, v);
            if (b >= best * 1.1f + 0.0005f) continue;
            const float sm = fit_smoothing(type, f2 * 0.5f);
            const float sc = sm * (b * sqrtf(b) + 0.2f * b + 0.01f);
            if (sc < r->score) { r->score = sc; r->smooth = sm; r->freq10 = f2 * 5; r->vibr = (uint8_t)(b * 100 + 0.5f); }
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
    uint8_t best = 0;
    float bs = 0, bm = 0;
    for (uint8_t i = 0; i < FTS_SHAPER_LAST; ++i) {
        const float s = fx[i].score + fy[i].score, m = fx[i].smooth + fy[i].smooth;
        // Klipper: a shaper wins if its score is 20 % better, or 5 % better with 10 % less smoothing
        if (!best || s * 1.2f < bs || (s * 1.05f < bs && m * 1.1f < bm)) { best = i + 1; bs = s; bm = m; }
    }
    return best;
}
#endif
