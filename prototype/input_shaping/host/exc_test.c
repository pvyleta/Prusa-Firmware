// Host test of the resonance test excitation (FTS_EXCITE, fts_excite() in fts_core.h).
// A sweep on X, 5 to 150 Hz, with Klipper's default amplitude (75 mm/s^2 per Hz, 100 steps/mm):
// - the steps the DDA makes follow the commanded sine: fundamental of the step position within
//   a few % of the commanded amplitude (the steps are whole 1/8 microsteps);
// - frequency changes keep the phase, the amplitude ramps: no step rate above the limit;
// - once the amplitude is back at 0 the excitation ends by itself and the axis is exactly back
//   where it started, with nothing left in the pipeline.
// Build and run: make exc_test
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "fts_core.c"
#include "fts_shapers.h"

static long pos[4];
const fts_block_t *fts_hook_next_block(void) { return 0; }
void fts_hook_block_done(void) {}
void fts_hook_set_dir(uint8_t axis, uint8_t negative) { (void)axis; (void)negative; }
// One tick of the motors: the steps the tick boundary plans (fts_event_boundary) are counted at once.
static void ev_tick_steps(void)
{
    fts_ev_out_t o;
    if (fts_event_boundary(&o)) return;
    for (uint8_t a = 0; a < 4; ++a) pos[a] += ((o.dir >> a) & 1) ? -(long)o.n[a] : (long)o.n[a];
}

static long maxrate; // most steps in one tick
static void tick(void)
{
    while (fts_produce()) {}
    long p0 = pos[0];
    ev_tick_steps();
    if (labs(pos[0] - p0) > maxrate) maxrate = labs(pos[0] - p0);
}

int main(void)
{
    fts_init();
    fts_taps_t t[FTS_NUM_AXIS];
    fts_compute_taps(0, 0, 0, 0, 0.1f, t); // no shaper, as during the test
    fts_set_taps(t);
    int fail = 0;
    double worst = 0, worst_est = 0;
    // every point of the sweep (res_sweep(): whole Hz + 24 / 65.536 Hz), from 5 to 135 Hz
    for (int fi = 5; fi <= 135; ++fi) {
        const double amp_mm = 75.0 / (4 * M_PI * M_PI * fi); // a = 75 f mm/s^2
        const uint16_t amp = (uint16_t)lround(amp_mm * 100 * 256);
        const uint16_t dph = (uint16_t)(((uint32_t)fi * 8389 + 64) >> 7) + 24;
        fts_excite(0, dph, amp);
        const double fr = dph * 1000.0 / 65536; // the frequency actually made
        // settle (ramp and pipeline), then the fundamental of the step position over whole cycles
        for (int i = 0; i < 200; ++i) tick();
        const int n = (int)lround(ceil(0.5 * fr) * 1000 / fr); // ticks in whole cycles, >= 0.5 s
        double si = 0, co = 0, mean = 0;
        // the phase of the tick about to be made, at its end (where the position is reached),
        // minus the pipeline delay does not matter for the amplitude
        for (int i = 0; i < n; ++i) {
            tick();
            const double ph = 2 * M_PI * fr * i / 1000;
            si += pos[0] * sin(ph); co += pos[0] * cos(ph); mean += pos[0];
        }
        const double a = 2 * sqrt(si * si + co * co) / n, want = amp / 256.0;
        // what the firmware assumes (fts_core.h): the fundamental of the whole-step staircase
        double est = 0;
        for (double x = 0.5; x < want; x += 1) est += sqrt(1 - (x / want) * (x / want));
        est *= 4 / M_PI;
        const double eerr = fabs(est / a - 1);
        if (eerr > worst_est) worst_est = eerr;
        if (eerr > 0.05) { printf("FAIL model of the amplitude made at %.1f Hz: %.3f vs %.3f\n", fr, est, a); fail = 1; }
        const double err = fabs(a / want - 1);
        if (err > worst) worst = err;
        printf("%5.1f Hz: commanded %6.2f steps, made %6.2f (%+.1f %%), model %6.2f, mean %+.2f\n", fr, want, a, 100 * (a / want - 1), est, mean / n);
        // whole steps: a few steps of amplitude are made only roughly (the model corrects it)
        if (err > 0.05 && want >= 6) { printf("FAIL amplitude at %.1f Hz\n", fr); fail = 1; }
        if (err > 0.30) { printf("FAIL amplitude at %.1f Hz\n", fr); fail = 1; }
    }
    fts_excite(0, (uint16_t)lround(150.0 * 65536 / 1000), 0);
    int t_end = 0;
    while (fts_busy() && t_end < 10000) { tick(); ++t_end; }
    for (int i = 0; i < 100; ++i) tick();
    printf("ended after %d ticks, position %ld, excitation %s, pipeline %s, max %ld steps per tick\n", t_end, pos[0],
           fts_exciting() ? "ON" : "off", fts_busy() ? "BUSY" : "empty", maxrate);
    if (pos[0] != 0 || fts_exciting() || fts_busy()) { printf("FAIL end state\n"); fail = 1; }
    if (maxrate > 20) { printf("FAIL step rate\n"); fail = 1; }
    printf("excitation: %s, amplitude made within %.1f %% of the sine, model within %.2f %%\n", fail ? "FAILED" : "ok", 100 * worst, 100 * worst_est);
    return fail;
}
