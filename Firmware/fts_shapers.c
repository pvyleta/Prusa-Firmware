// Shaper definitions -> integer FIR taps. Same pulse definitions as Klipper's shaper_defs.py.
#if defined(FTS_STEPPER) || defined(FTS_STANDALONE)
#include "fts_shapers.h"
#include <math.h>

#define MAX_PULSES 5

typedef struct {
    uint8_t n;
    float a[MAX_PULSES]; // amplitudes, normalised to sum 1
    float t[MAX_PULSES]; // times in ticks
} pulses_t;

static void make_pulses(uint8_t type, float freq, float zeta, pulses_t *p)
{
    p->n = 1; p->a[0] = 1; p->t[0] = 0;
    if (type == FTS_SHAPER_NONE || freq <= 0) return;
    const float df = sqrtf(1.f - zeta * zeta);
    const float td = (float)FTS_TICK_HZ / (freq * df); // damped period in ticks
    const float v = 0.05f;                             // vibration tolerance of the EI family
    float step = 0.5f;
    float K;
    if (type == FTS_SHAPER_MZV) { K = expf(-0.75f * zeta * (float)M_PI / df); step = 0.375f; }
    else K = expf(-zeta * (float)M_PI / df);
    const float K2 = K * K;
    switch (type) {
    case FTS_SHAPER_ZV:
        p->n = 2; p->a[0] = 1; p->a[1] = K; break;
    case FTS_SHAPER_MZV: {
        const float a1 = 1.f - 0.70710678f;
        p->n = 3; p->a[0] = a1; p->a[1] = (1.41421356f - 1.f) * K; p->a[2] = a1 * K2; break; }
    case FTS_SHAPER_ZVD:
        p->n = 3; p->a[0] = 1; p->a[1] = 2 * K; p->a[2] = K2; break;
    case FTS_SHAPER_EI: {
        const float a1 = 0.25f * (1.f + v);
        p->n = 3; p->a[0] = a1; p->a[1] = 0.5f * (1.f - v) * K; p->a[2] = a1 * K2; break; }
    case FTS_SHAPER_2HUMP_EI: {
        const float V2 = v * v;
        const float X = powf(V2 * (sqrtf(1.f - V2) + 1.f), 1.f / 3.f);
        const float a1 = (3.f * X * X + 2.f * X + 3.f * V2) / (16.f * X);
        const float a2 = (0.5f - a1) * K;
        p->n = 4; p->a[0] = a1; p->a[1] = a2; p->a[2] = a2 * K; p->a[3] = a1 * K2 * K; break; }
    case FTS_SHAPER_3HUMP_EI: {
        const float a1 = 0.0625f * (1.f + 3.f * v + 2.f * sqrtf(2.f * (v + 1.f) * v));
        const float a2 = 0.25f * (1.f - v) * K;
        p->n = 5; p->a[0] = a1; p->a[1] = a2; p->a[2] = (0.5f * (1.f + v) - 2.f * a1) * K2;
        p->a[3] = a2 * K2; p->a[4] = a1 * K2 * K2; break; }
    default: return;
    }
    float sum = 0;
    for (uint8_t i = 0; i < p->n; ++i) { p->t[i] = step * td * i; sum += p->a[i]; }
    for (uint8_t i = 0; i < p->n; ++i) p->a[i] /= sum;
}

static float centroid(const pulses_t *p)
{
    float c = 0;
    for (uint8_t i = 0; i < p->n; ++i) c += p->a[i] * p->t[i];
    return c;
}

// Place the pulses on the 1 ms grid. A pulse between two ticks is split linearly between them
// (a first-order fractional delay). Weights are rounded so that they sum to exactly 256, which
// is what makes the shaper lossless in steps.
static uint8_t quantise(const pulses_t *p, float shift, fts_taps_t *out)
{
    float w[FTS_HIST];
    for (uint8_t i = 0; i < FTS_HIST; ++i) w[i] = 0;
    for (uint8_t i = 0; i < p->n; ++i) {
        float t = p->t[i] + shift;
        if (t < 0) t = 0;
        uint8_t i0 = (uint8_t)t;
        float fr = t - i0;
        if (i0 + 1u >= FTS_HIST) return 0;
        w[i0] += p->a[i] * (1.f - fr);
        w[i0 + 1] += p->a[i] * fr;
    }
    // largest-remainder rounding to a total of 256
    uint16_t q[FTS_HIST];
    int16_t total = 0;
    for (uint8_t i = 0; i < FTS_HIST; ++i) { q[i] = (uint16_t)(w[i] * 256.f); total += q[i]; }
    while (total < 256) {
        uint8_t best = 0; float br = -1;
        for (uint8_t i = 0; i < FTS_HIST; ++i) {
            float r = w[i] * 256.f - q[i];
            if (r > br) { br = r; best = i; }
        }
        ++q[best]; w[best] = q[best] / 256.f; ++total;
    }
    uint8_t n = 0;
    for (uint8_t i = 0; i < FTS_HIST; ++i) {
        uint16_t x = q[i];
        while (x) { // a weight of 256 does not fit in a byte: store it as two taps
            if (n >= FTS_MAX_TAPS) return 0;
            uint8_t part = x > 255 ? 128 : (uint8_t)x;
            out->tap[n].delay = i; out->tap[n].weight = part; ++n;
            x -= part;
        }
    }
    out->ntaps = n;
    return 1;
}

uint8_t fts_compute_taps(uint8_t type_x, float freq_x, uint8_t type_y, float freq_y, float zeta,
                         fts_taps_t out[FTS_NUM_AXIS])
{
    pulses_t px, py, pd;
    make_pulses(type_x, freq_x, zeta, &px);
    make_pulses(type_y, freq_y, zeta, &py);
    const float cx = centroid(&px), cy = centroid(&py);
    float dc = cx > cy ? cx : cy; // common delay: every axis is centred on it
    // at least half the pressure advance window, so that the window around E's delay fits
    if (dc < (float)FTS_PA_HALF) dc = (float)FTS_PA_HALF;
    pd.n = 1; pd.a[0] = 1; pd.t[0] = 0;
    uint8_t ok = quantise(&px, dc - cx, &out[FTS_X]) && quantise(&py, dc - cy, &out[FTS_Y])
              && quantise(&pd, dc, &out[FTS_Z]) && quantise(&pd, dc, &out[FTS_E]);
    if (!ok) {
        for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) quantise(&pd, 0, &out[a]);
    }
    return ok;
}
#endif // FTS_STEPPER || FTS_STANDALONE
