// Resonance measurement, see resonance.h.
#include "resonance.h"
#include "bglend.h"
#if defined(ACCEL_ADXL345) && defined(FTS_STEPPER)
#include <math.h>
#include <string.h>
#include "Marlin.h"
#include "stepper.h"
#include "temperature.h"
#include "adxl345.h"
#include "fts_core.h"
#include "ConfigurationStore.h"

#define RES_ODR_CODE 0x0C // 400 Hz (bandwidth 200 Hz); one sample costs ~0.6 ms of software I2C

// Reads and drops the sensor's samples for at least ms milliseconds (0: what is there now),
// keeping the heaters going. Returns how many came; *over is set if the FIFO overflowed.
static uint16_t res_drop(uint16_t ms, uint8_t *over)
{
    uint16_t n = 0;
    const uint16_t t0 = _millis();
    do {
        uint8_t k = adxl345_available();
        if (k >= 32) *over = 1; // a full FIFO may have overflowed
        if (k > 32) k = 0;      // ADXL345_BUS_ERROR
        for (; k; --k) { int16_t a[3]; adxl345_read_xyz(a); ++n; }
        manage_heater();
    } while ((uint16_t)(_millis() - t0) < ms);
    return n;
}

// Lock-in sums of one frequency point, static to keep the code small.
BG_LEND static int32_t r_sum[6]; // sine of x, y, z, then cosine
static int16_t r_off[3];

// The reference sine at 128, rounded (a floored one has a mean of -1/2, which would let the offset
// leak in), 128 itself clipped to 127.
static int8_t res_ref(uint16_t p)
{
    const int16_t v = ((fts_sine(p) >> 1) + 64) >> 7; // (sine + 128) >> 8, but that sum overflows 16 bits at the peak
    return (int8_t)(v > 127 ? 127 : v);
}

// Correlates n samples with a sine that advances by dph / 2^32 of a cycle per sample.
// Returns false if samples were lost (FIFO overflow, bus error) or stopped coming: the sensor
// gets 4 ms per sample (2.5 ms at 400 Hz), so a sensor that answers but no longer samples (a
// brown-out puts it back into standby) can't keep the axis shaking.
// Not inlined: in the big frame of the sweep and M957 its locals would cost 0.3 KB more.
static bool __attribute__((noinline)) res_lockin(uint16_t n, uint32_t dph)
{
    uint8_t over = 0;
    res_drop(0, &over); // start fresh
    const uint16_t t0 = _millis();
    uint32_t ph = 0;
    memset(r_sum, 0, sizeof(r_sum));
    for (uint16_t i = 0; i < n; ) {
        uint8_t k = adxl345_available();
        if (k >= 32) return false; // overflow or bus error
        if (!k) {
            if ((uint16_t)(_millis() - t0) > 4 * n) return false;
            manage_heater();
            continue;
        }
        for (; k && i < n; --k, ++i, ph += dph) {
            int16_t a[3];
            if (adxl345_read_xyz(a)) return false;
            const uint16_t p = (uint16_t)(ph >> 16);
            const int8_t s = res_ref(p), c = res_ref(p + 0x4000);
            for (uint8_t j = 0; j < 3; ++j) {
                if (!i) r_off[j] = a[j]; // gravity and offset out: the rest is small, so is its leak
                const int16_t d = a[j] - r_off[j];
                r_sum[j] += (int32_t)d * s; r_sum[j + 3] += (int32_t)d * c;
            }
        }
    }
    return true;
}

uint8_t res_sweep(uint8_t axis, uint8_t accel_per_hz, uint16_t *out, bool echo, uint8_t *detail)
{
    *detail = 0;
    uint8_t id;
    uint8_t res = adxl345_init(RES_ODR_CODE, &id);
    if (res != ADXL345_OK) { *detail = res; adxl345_stop(); return RES_ERR_SENSOR; }
    // the sensor's sample rate against the AVR's clock (its own clock is only good to a few %):
    // samples in 2 s; per sample the phase of f advances by f / (N / 2) of a cycle
    uint8_t lost = 0;
    res_drop(0, &lost);
    const uint16_t n2 = res_drop(2000, &lost);
    if (n2 < 600 || n2 > 1000) { *detail = n2 > 255 ? 255 : n2; adxl345_stop(); return RES_ERR_DATA; } // 800 expected
    const uint32_t q = (131072000UL + n2 / 2) / n2; // per sample, 2^32 / 65.536 per dph of a tick
    if (echo) printf_P(PSTR("Resonance %c: %u samples in 2 s\n"), 'X' + axis, n2);
    if (axis == X_AXIS) enable_x(); else enable_y();
    st_fts_set_shaper(0, 0, 0, 0); // the sine must reach the motor unfiltered
    // a = accel_per_hz * f = amp * (2 pi f)^2  ->  amp = ka / f (amp in 1/256 step)
    const uint32_t ka = (uint32_t)(accel_per_hz * cs.axis_steps_per_mm[axis] * (256.f / (4 * (float)M_PI * (float)M_PI)));
    uint16_t dph = 0;
    for (uint8_t f = RES_F_MIN; f <= RES_F_MAX && res == RES_OK; ++f) {
        uint32_t amp = ka / f;
        if (amp > 32000) amp = 32000;
        // f + 0.37 Hz: a whole-Hz frequency can lock to the 1 ms tick (125 Hz = 8 ticks), which makes
        // the whole-step staircase differ from the model below by up to 16 %
        dph = (uint16_t)(((uint32_t)f * 8389 + 64) >> 7) + RES_F_OFS; // f * 65.536 + 0.37 Hz
        // a crash stop ends the sweep: st_fts_excite() would start the shaking again. The stop comes from an
        // interrupt, so the check and the change are one step. (The start waits for the moves: interrupts on.)
        bool go = true;
        if (f == RES_F_MIN) go = st_fts_excite(axis, dph, (uint16_t)amp);
        else {
            CRITICAL_SECTION_START;
            if (!st_fts_exciting()) res = RES_ERR_STOPPED;
            else go = st_fts_excite(axis, dph, (uint16_t)amp);
            CRITICAL_SECTION_END;
        }
        if (!go) res = RES_ERR_MOVE;
        if (res != RES_OK) break;
        const uint32_t sdph = dph * q;
        // whole cycles, at least 2 and about 0.25 s, in samples
        const uint8_t cyc = f < 8 ? 2 : (uint8_t)((f + 3) / 4);
        const uint16_t h = (uint16_t)(sdph >> 16);
        const uint16_t n = (uint16_t)(((uint32_t)cyc * 65536 + h / 2) / h);
        for (uint8_t tries = 0; ; ) {
            // settle: the ramp and the delay line at the start, the transient of the step otherwise
            res_drop((f == RES_F_MIN ? 200 : 100) + 1000 / f, &lost);
            const bool ok = st_fts_exciting() && res_lockin(n, sdph);
            if (!st_fts_exciting()) { res = RES_ERR_STOPPED; break; } // also in the middle of the samples
            if (ok) break;
            if (++tries == 3) { res = RES_ERR_DATA; break; }
        }
        if (res != RES_OK) break;
        // response amplitude over all three sensor axes, 3.9 mg = 38.26 mm/s^2 per count, sines at 128
        float p = 0;
        for (uint8_t j = 0; j < 6; ++j) { const float s = r_sum[j]; p += s * s; }
        const float acc = sqrtf(p) * (2 * 38.26f / 128) / n;
        // the whole-step staircase of A sin: fundamental (4 / pi) sum sqrt(1 - ((k - 1/2) / A)^2) (fts_core.h)
        // in 1/256 step: sum sqrt(amp^2 - x^2), x = 128, 384, ... below amp
        uint32_t made = 0;
        for (uint16_t x = 128; x < amp; x += 256) made += (uint16_t)sqrtf((float)(amp * amp - (uint32_t)x * x));
        const float k = made ? (float)(amp * amp) * ((float)M_PI / 1024) / made : 1; // A / made, A = amp / 256
        float v = acc * k;
        if (v > 65535.f) v = 65535.f;
        if (out) out[f - RES_F_MIN] = (uint16_t)v;
        if (echo) printf_P(PSTR("Resonance %c %u Hz: %u mm/s2, steps %u %%\n"), 'X' + axis, f,
                           (uint16_t)v, (uint16_t)(100 / k));
    }
    // ramp down; it ends by itself exactly where it started
    st_fts_excite(axis, dph, 0);
    const uint16_t t0 = _millis();
    while (st_fts_exciting() && (uint16_t)(_millis() - t0) < 1000) manage_heater();
    st_synchronize();
    fts_shaper_apply(); // the shaper as set before
    adxl345_stop();
    return res;
}
#endif
