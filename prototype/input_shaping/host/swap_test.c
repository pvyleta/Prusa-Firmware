// Host test of fts_set_taps_live() (FTS_EXCITE): the Y shaper changes while Y moves (M74).
// Y shakes (fts_excite) with MZV X 50 / Y 40 Hz; mid-motion the Y shaper changes to 35 Hz.
// - every step comes out exactly once: Y ends exactly where it started;
// - during the change the position stays between the two plain runs (+-1 step), no faster;
// - a plain swap of the taps (no hand-over) does lose steps, so the first check can fail;
// - a change that would move Z/E's delay (Y at 12 Hz) is refused with 2.
// Build and run: make swap_test
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "fts_core.c"
#include "fts_shapers.h"

static long pos[4];
static int8_t dirs[4] = {1, 1, 1, 1};
const fts_block_t *fts_hook_next_block(void) { return 0; }
void fts_hook_block_done(void) {}
void fts_hook_set_dir(uint8_t axis, uint8_t negative) { dirs[axis] = negative ? -1 : 1; }
void fts_hook_step(uint8_t axis) { pos[axis] += dirs[axis]; }

static void tick(void)
{
    while (fts_produce()) {}
    fts_tick_boundary();
    while (!fts_dda_event()) {}
}

#define N 900
// mode 0: Y 40 Hz throughout, 1: Y 35 Hz throughout, 2: live change at tick 300, 3: plain swap
static long run(int mode, long *trace)
{
    fts_init();
    memset(pos, 0, sizeof(pos));
    for (int a = 0; a < 4; ++a) dirs[a] = 1; // fts_init() starts all directions positive
    fts_taps_t t[FTS_NUM_AXIS], t2[FTS_NUM_AXIS];
    fts_compute_taps(2, 50, 2, mode == 1 ? 35 : 40, 0.1f, t);
    fts_set_taps(t);
    fts_compute_taps(2, 50, 2, 35, 0.1f, t2);
    fts_excite(1, (uint16_t)(27.3 * 65.536), 50 * 256); // 27.3 Hz, 0.5 mm (86 mm/s, below the DDA limit)
    for (int i = 0; i < N; ++i) {
        if (i == 300 && mode == 2 && fts_set_taps_live(t2) != 1) { printf("FAIL live change refused\n"); exit(1); }
        if (i == 300 && mode == 3) taps[1] = t2[1];
        if (i == 600) fts_excite(1, (uint16_t)(27.3 * 65.536), 0);
        tick();
        if (trace) trace[i] = pos[1];
    }
    for (int i = 0; i < 300 || fts_busy(); ++i) tick();
    if (pos[1] != fts_position[1]) { printf("FAIL steps %ld, position %ld\n", pos[1], (long)fts_position[1]); exit(1); }
    return pos[1];
}

int main(void)
{
    static long a[N], b[N], c[N];
    int fail = 0;
    run(0, a); run(1, b);
    const long end = run(2, c);
    // between the two plain runs (+-1 step), and no faster than either of them
    long out = 0, gap = 0, vmax = 0, vswap = 0;
    for (int i = 0; i < N; ++i) {
        const long lo = a[i] < b[i] ? a[i] : b[i], hi = a[i] < b[i] ? b[i] : a[i];
        const long o = c[i] < lo ? lo - c[i] : c[i] > hi ? c[i] - hi : 0;
        if (o > out) out = o;
        if (hi - lo > gap) gap = hi - lo;
        if (i) {
            const long va = labs(a[i] - a[i - 1]), vb = labs(b[i] - b[i - 1]), vc = labs(c[i] - c[i - 1]);
            if (va > vmax) vmax = va;
            if (vb > vmax) vmax = vb;
            if (vc > vswap) vswap = vc;
        }
    }
    const long plain = run(3, 0);
    printf("live change: ends %ld steps off, at most %ld steps outside the two shapers' paths (%ld apart), "
           "%ld steps/ms max (plain runs %ld); plain swap ends %ld off\n", end, out, gap, vswap, vmax, plain);
    if (end) { printf("FAIL live change lost steps\n"); fail = 1; }
    if (out > 1) { printf("FAIL live change moved off the shapers' paths\n"); fail = 1; }
    if (vswap > vmax + 1) { printf("FAIL live change made a speed jump\n"); fail = 1; }
    if (!plain) { printf("FAIL plain swap kept the steps: the test can't see a loss\n"); fail = 1; }
    fts_taps_t t[FTS_NUM_AXIS];
    fts_init();
    fts_compute_taps(2, 50, 2, 40, 0.1f, t); fts_set_taps(t);
    fts_compute_taps(2, 50, 2, 12, 0.1f, t);
    if (fts_set_taps_live(t) != 2) { printf("FAIL change that moves Z/E's delay not refused\n"); fail = 1; }
    printf("live shaper change: %s\n", fail ? "FAILED" : "ok");
    return fail;
}
