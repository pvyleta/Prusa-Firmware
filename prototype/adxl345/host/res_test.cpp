// Host test of the resonance sweep (Firmware/resonance.cpp) with a simulated sensor and stepper:
// a resonator response G(f) with gravity, noise and a sensor clock 0.8 % slow; the stepper makes
// a fraction of the commanded sine (whole steps). The sweep must give G(f) * accel within 3 % or one count of the sensor.
// res_run.sh compiles a copy of resonance.cpp next to the stub headers in stub/.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include "Marlin.h"
#include "resonance.h"
#include "adxl345.h"
#include "fts_core.h"

ConfigurationStore cs = {{100, 100, 400, 280}};
static double t_ms;              // simulated time
static const double ODR = 396.8; // sensor clock 0.8 % slow
static long taken;               // samples read
static bool on;
static double crash_at = 1e30; // a crash stop: the shaking ends at once, the sensor keeps sampling
static bool crashed;
static int restarts;           // excitation started again after it
static double fr, made_ratio = 1, accel_cmd;
static uint8_t cur_axis;
static double gain(double f) { const double f0 = 52, z = 0.1, r = f / f0; return 1 / sqrt((1 - r * r) * (1 - r * r) + 4 * z * z * r * r); }
static double expect(double f) { return gain(f) * accel_cmd * f; }

unsigned long _millis() { t_ms += 0.05; return (unsigned long)t_ms; }
void manage_heater() { t_ms += 0.2; }
int printf_P(const char *fmt, ...) { va_list a; va_start(a, fmt); int r = vprintf(fmt, a); va_end(a); return r; }
void enable_x() {}
void enable_y() {}
bool irq_off;
void st_synchronize() { if (irq_off) { printf("FAIL waits for the moves with the interrupts off\n"); exit(1); } }
static int shaper_off, shaper_back;
bool st_fts_set_shaper(uint8_t tx, float, uint8_t ty, float) { if (!tx && !ty) ++shaper_off; return true; }
void fts_shaper_apply() { ++shaper_back; }
uint8_t adxl345_init(uint8_t, uint8_t *id) { *id = 0xE5; taken = (long)(t_ms * ODR / 1000); return 0; }
void adxl345_stop() {}
static double stall_at = 1e30; // from then on the sensor answers but sends no samples
uint8_t adxl345_available()
{
    if (t_ms > stall_at) return 0;
    const long due = (long)(t_ms * ODR / 1000) - taken;
    if (due > 32) { taken += due - 32; return 32; } // the FIFO keeps the newest 32
    return (uint8_t)due;
}
uint8_t adxl345_read_xyz(int16_t a[3])
{
    const double t = ++taken / ODR;
    t_ms += 0.6;
    if (t_ms > crash_at) { on = false; crash_at = 1e30; crashed = true; }
    const double acc = on ? expect(fr) * made_ratio * sin(2 * M_PI * fr * t + 1) / 38.26 : 0; // counts
    const double share[3] = {0.8, 0.5, 0.33};
    const double g[3] = {3, -5, 256};
    for (int j = 0; j < 3; ++j) a[j] = (int16_t)lround(g[j] + acc * share[j] + (rand() % 5 - 2));
    return 0;
}
bool st_fts_excite(uint8_t axis, uint16_t dph, uint16_t amp)
{
    if (!on) {
        if (!amp) return true;
        if (crashed) ++restarts;
        st_synchronize();
    }
    cur_axis = axis; fr = dph * 1000.0 / 65536; on = amp != 0;
    // whole steps: the staircase's fundamental (fts_core.h), what the firmware corrects for
    const double A = amp / 256.0;
    double b1 = 0;
    for (double x = 0.5; x < A; x += 1) b1 += sqrt(1 - (x / A) * (x / A));
    made_ratio = amp ? b1 * 4 / M_PI / A : 1;
    return true;
}
bool st_fts_exciting() { return on; }
avr_int fts_sine(uint16_t ph) { return {(int16_t)lround(32767 * sin(2 * M_PI * (ph >> 8) / 256))}; }

int main()
{
    int fail = 0;
    for (int axis = 0; axis < 2; ++axis) {
        accel_cmd = axis ? 75 : 50;
        uint16_t out[RES_POINTS];
        uint8_t detail;
        const uint8_t r = res_sweep(axis, (uint8_t)accel_cmd, out, false, &detail);
        if (r) { printf("FAIL sweep %c returned %d/%d\n", 'X' + axis, r, detail); fail = 1; continue; }
        double worst = 0; int wf = 0;
        for (int i = 0; i < RES_POINTS; ++i) {
            const int f = RES_F_MIN + i;
            const double e = expect((round(f * 65.536) + RES_F_OFS) / 65.536), err = fabs(out[i] / e - 1);
            if (err > worst) { worst = err; wf = f; }
            if (err > 0.03 && fabs(out[i] - e) > 40) { /* 3 % or one count (3.9 mg) */ printf("FAIL %c %d Hz: %u vs %.0f mm/s2\n", 'X' + axis, f, out[i], e); fail = 1; }
        }
        printf("sweep %c, %d mm/s2 per Hz: %d points within %.1f %% (worst at %d Hz), peak %u mm/s2 at 52 Hz\n",
               'X' + axis, (int)accel_cmd, RES_POINTS, 100 * worst, wf, out[52 - RES_F_MIN]);
    }
    // a sensor that stops sampling (brown-out) mid-sweep, and one that never samples: the sweep
    // ends with RES_ERR_DATA and the axis no longer shakes
    {
        uint16_t out[RES_POINTS];
        uint8_t detail;
        const double starts[2] = {20000, 0};
        for (int k = 0; k < 2; ++k) {
            stall_at = t_ms + starts[k];
            const double t0 = t_ms;
            const uint8_t r = res_sweep(1, 75, out, false, &detail);
            printf("sensor stops %s: sweep returned %d after %.1f s, shaking %s\n", k ? "at once" : "after 20 s", r, (t_ms - t0) / 1000, on ? "ON" : "off");
            if (r != RES_ERR_DATA || on) { printf("FAIL sweep with a stalled sensor\n"); fail = 1; }
            stall_at = 1e30;
        }
    }
    // a crash stop at any time of the sweep, also while the sensor is sampled: the sweep ends, no new shaking
    int stops = 0;
    for (double at = 3000; at < 20000; at += 37, ++stops) {
        uint16_t out[RES_POINTS];
        uint8_t detail;
        restarts = 0; crashed = false; on = false;
        crash_at = t_ms + at;
        const double t0 = t_ms;
        const uint8_t r = res_sweep(0, 75, out, false, &detail);
        if (r != RES_ERR_STOPPED || restarts || t_ms - t0 > at + 1000) {
            printf("FAIL crash stop after %.0f ms: sweep returned %d after %.0f ms, %d restarts\n", at, r, t_ms - t0, restarts);
            fail = 1; break;
        }
    }
    crash_at = 1e30;
    printf("sweep stopped by a crash at %d times: %s\n", stops, fail ? "FAILED" : "ended each time, no restart");
    if (shaper_off != 3 + stops || shaper_back != 3 + stops) { printf("FAIL shaper off %d times, set back %d times (%d sweeps that started)\n", shaper_off, shaper_back, 3 + stops); fail = 1; }
    printf("resonance sweep: %s, simulated time %.0f s\n", fail ? "FAILED" : "ok", t_ms / 1000);
    return fail;
}
