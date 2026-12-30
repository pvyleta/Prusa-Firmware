// Host test of the harmonic compensation with event-driven stepping (fts_core.c).
// Random speeds and reversals on X, as hc_test.c: each tick goes through fts_event_boundary()
// and the steps get their times as the step interrupt makes them (fts_event_avr.h). Every step
// must fall where the ideal position crosses the cell boundary, the boundaries shifted by the
// table: the position error at the step time, in 1/4096 step, and the time error it means.
// Steps that a change of the gain or a reversal left behind the axis come at once (at or
// before the tick start) and are counted apart. Between runs the axis is moved outside, as the
// stock interrupt does. Now and then a babystep moves the motor a step that the plan does not
// know of (fts_hc_move_idx): the steps after it must still fall on the shifted boundaries.
// Build and run: make evhc_test (needs -DFTS_HARMONICS)
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "fts_core.c"

const fts_block_t *fts_hook_next_block(void) { return 0; }
void fts_hook_block_done(void) {}
void fts_hook_set_dir(uint8_t axis, uint8_t negative) { (void)axis; (void)negative; }

static int8_t tab[32];
static long base, pos, bs; // bs: babysteps, the motor's lead over the plan

static long bound(long j) // shift of the boundary above step position j, in 1/4096 step
{
    return (long)fts_hc_gain[0] * tab[((j - base) % 32 + 32) % 32];
}

static void make_table(double a1, double p1, double a2, double p2)
{
    for (int j = 0; j < 32; ++j) {
        double t = 2 * M_PI * (j + 0.5) / 32;
        tab[j] = (int8_t)lround(256 * (a1 * sin(t + p1) + a2 * sin(2 * t + p2)));
    }
    for (int j = 0; j < 32; ++j) {
        int dd = tab[j] - tab[(j + 1) & 31];
        if (dd > FTS_HC_MAX_DD || dd < -FTS_HC_MAX_DD) { printf("table too steep\n"); exit(1); }
    }
}

int main(void)
{
    long long x = 0; // ideal position, 1/4096 step
    long bad = 0, steps = 0, early = 0, ticks3 = 0;
    double maxerr = 0, maxus = 0, sum2 = 0; long nus = 0;
    srand(1);
    fts_init();
    // The speed thresholds of the quarters: fts_hc_gate() works them out with one 16 bit division (it runs
    // with interrupts off). They must be from + (full - from) * k / 3, for every span and remainder.
    for (uint32_t from = 0; from < 65536; from += 4369)
        for (uint32_t full = from; full < 65536; ++full) {
            fts_hc_gate(0, (uint16_t)from, (uint16_t)full, 0);
            for (uint8_t k = 0; k < 4; ++k)
                if (hc_thresh[0][k] != (uint16_t)(from + (full - from) * k / 3)) ++bad;
        }
    fts_init();
    for (int round = 0; round < 40; ++round) {
        if (round == 0) make_table(0, 0, 0, 0);
        else make_table((rand() % 300) / 1000.0, rand() % 7, (rand() % 150) / 1000.0, rand() % 7);
        base = pos;
        const int gated = round % 3 == 2;
        fts_hc_gate(0, gated ? 1000 : 0, gated ? 1600 : 0, round % 6 == 5 ? 5000 : 0);
        fts_hc_set(0, tab);
        for (int run = 0; run < 4; ++run) {
            int dir = fts_dda.dir & 1;
            if (run) {
                int n = rand() % 201 - 100;
                pos += n; x += n * 4096LL;
                fts_hc_idx[0] = (uint8_t)((fts_hc_idx[0] + n) & 31);
                fts_hc_rest();
            }
            for (long tick = 0; tick < 50000; ++tick) {
                uint16_t mag = 0;
                int r = rand() % 100;
                if (r < 10) dir = !dir;
                // up to 9000 / 4096 * 16 = 35 steps per tick, and now and then the fastest
                if (r < 60) mag = rand() % 3000; else if (r < 75) mag = rand() % 9000; else if (r < 78) mag = 32767 - rand() % 2000;
                if (tick >= 49990) { // back to a whole step and stand still
                    long long rem = ((x % 4096) + 4096) % 4096;
                    long long need = dir ? rem : (4096 - rem) % 4096;
                    mag = (tick == 49990) ? (uint16_t)(need / 16) : 0;
                }
                fts_seg_t *s = &segq[seg_head];
                s->dir = (uint8_t)dir; s->mag[0] = mag; s->mag[1] = s->mag[2] = s->mag[3] = 0;
                s->hc[0] = hc_target(0, mag); s->hc[1] = hc_target(1, 0);
                seg_head = (seg_head + 1) & (FTS_SEG_Q - 1);
                fts_ev_out_t o;
                const long long x0 = x;
                if (tick < 49990 && rand() % 50 == 0) { // a babystep between two ticks
                    const int8_t d = rand() % 2 ? 1 : -1;
                    fts_hc_move_idx(0, d); pos += d; bs += d;
                }
                const uint8_t idle = fts_event_boundary(&o);
                if (idle || !mag) continue;
                const int sg = dir ? -1 : 1;
                x += sg * 16LL * mag;
                // the step interrupt's arithmetic, 1/256 count; one DDA period is 125 counts
                uint32_t t = o.t1[0];
                uint8_t j = o.j[0];
                if (o.q[0]) ++ticks3;
                for (uint8_t k = 0; k < o.n[0]; ++k) {
                    const double tp = (int32_t)t / 256.0 / 125.0; // DDA periods after the tick start
                    const double xi = x0 + sg * tp * mag;
                    // the boundary this step crosses: above pos moving up, above pos - 1 moving down
                    const long jb = dir ? pos - 1 : pos;
                    const double b = (2.0 * (jb - bs) + 1) * 2048 + bound(jb);
                    pos += sg; ++steps;
                    const double e = fabs(xi - b);
                    if ((int32_t)t <= 0 && (sg > 0 ? b < x0 : b > x0)) { ++early; }
                    else {
                        if (e > maxerr) maxerr = e;
                        if (e > 2 && e / mag * 62.5 > maxus) maxus = e / mag * 62.5;
                        const double us = e / mag * 62.5;
                        sum2 += us * us; ++nus;
                        if (e / mag * 62.5 > 1.0 && e > 2) { if (bad < 10) printf("tick %ld step %u of %u: off by %.1f/4096 step (%.2f us), m %u q %u\n", tick, k, o.n[0], e, e / mag * 62.5, mag, o.q[0]); ++bad; }
                    }
                    t += o.dt[0];
                    if (o.q[0]) { t -= (uint32_t)(fts_hc_dd[0][j] + 32) * o.q[0]; j = (uint8_t)(j + sg) & 31; }
                }
                if (fts_dda.cnt[0] < 16 || fts_dda.cnt[0] > 60000) { printf("phase out of range: %u\n", fts_dda.cnt[0]); ++bad; }
            }
            if (x % 4096 || x / 4096 != pos - bs) { printf("round %d: rest position %ld, ideal %f\n", round, pos - bs, x / 4096.0); ++bad; }
        }
    }
    printf("%ld steps (%ld ticks with 3 or more), time error rms %.3f us, largest %.2f us (more than 2/4096 step off), largest position error %.1f/4096 step, %ld steps at once after a reversal or a gain change, %ld violations\n",
           steps, ticks3, sqrt(sum2 / nus), maxus, maxerr, early, bad);
    return bad != 0;
}
