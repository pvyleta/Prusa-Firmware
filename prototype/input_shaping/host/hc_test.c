// Host test of the harmonic compensation in the fixed-rate DDA (fts_core.h).
// Random speeds and reversals on X: after every DDA event the step position must be the
// cell that holds the ideal position, with the cell boundaries shifted by the table. Between
// runs the axis is moved outside the DDA, as the stock interrupt does.
// Build and run: make hc_test (needs -DFTS_HARMONICS)
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "fts_core.c"

static long pos[4];
static int8_t dirs[4] = {1, 1, 1, 1};
const fts_block_t *fts_hook_next_block(void) { return 0; }
void fts_hook_block_done(void) {}
void fts_hook_set_dir(uint8_t axis, uint8_t negative) { dirs[axis] = negative ? -1 : 1; }
void fts_hook_step(uint8_t axis) { pos[axis] += dirs[axis]; }

static int8_t tab[32];
static long base; // step position that had index 0 when the table was installed

static long bound(long j) // shift of the boundary above step position j, in 1/4096 step
{
    return 16L * tab[((j - base) % 32 + 32) % 32];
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
    long bad = 0, steps = 0, maxerr = 0;
    srand(1);
    fts_init();
    for (int round = 0; round < 40; ++round) {
        // new table, installed at rest on a whole step
        if (round == 0) make_table(0, 0, 0, 0);
        else make_table((rand() % 300) / 1000.0, rand() % 7, (rand() % 150) / 1000.0, rand() % 7);
        base = pos[0];
        fts_hc_set(0, tab);
        // four runs with the same table; between them the axis is moved by the "stock
        // interrupt": steps that only move the index, followed by fts_hc_rest()
        for (int run = 0; run < 4; ++run) {
        int dir = fts_dda.dir & 1;
        if (run) {
            int n = rand() % 201 - 100;
            pos[0] += n; x += n * 4096LL;
            fts_hc_idx[0] = (uint8_t)((fts_hc_idx[0] + n) & 31);
            fts_hc_rest();
        }
        for (long tick = 0; tick < 50000; ++tick) {
            uint16_t mag = 0;
            int r = rand() % 100;
            if (r < 10) dir = !dir;
            if (r < 70) mag = rand() % 3000; else if (r < 80) mag = rand() % 9000; // up to 2 steps per event
            if (tick >= 49990) { // come back to a whole step and stand still
                long long rem = ((x % 4096) + 4096) % 4096;
                long long need = dir ? rem : (4096 - rem) % 4096;
                // one tick is 16 events, and every position so far is a multiple of 16
                mag = (tick == 49990) ? (uint16_t)(need / 16) : 0;
            }
            fts_seg_t *s = &segq[seg_head];
            s->dir = (uint8_t)dir; s->mag[0] = mag; s->mag[1] = s->mag[2] = s->mag[3] = 0;
            seg_head = (seg_head + 1) & (FTS_SEG_Q - 1);
            if (fts_tick_boundary()) continue;
            for (;;) {
                long before = pos[0];
                uint8_t end = fts_dda_event();
                x += dir ? -(long long)mag : mag;
                steps += labs(pos[0] - before);
                // the cell of pos[0] runs from the boundary above pos-1 to the boundary above pos
                long long lo = (2 * pos[0] - 1) * 2048LL + bound(pos[0] - 1);
                long long hi = (2 * pos[0] + 1) * 2048LL + bound(pos[0]);
                long long e = x < lo ? lo - x : (x > hi ? x - hi : 0);
                if (e > maxerr) maxerr = e;
                if (e > 2) ++bad;
                if (end) break;
            }
        }
        if (x % 4096 || x / 4096 != pos[0]) { printf("round %d: rest position %ld, ideal %f\n", round, pos[0], x / 4096.0); ++bad; }
        }
    }
    printf("%ld steps, largest boundary error %ld/4096 step, %ld violations\n", steps, maxerr, bad);
    return bad != 0;
}
