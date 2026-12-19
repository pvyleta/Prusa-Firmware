// Host test of fts_set_taps_live() (FTS_EXCITE): the Y shaper changes while printing (M74).
// Y shakes (fts_excite) with MZV X 50 Hz, stops for 300 ms, shakes again. The change to the other
// Y shaper is asked for while Y moves.
// - It waits for the pause and swaps the taps there: the motion is exactly the old shaper's up to
//   the pause and exactly the new shaper's after it.
// - Forced to hand over while moving (no pause within the wait): Y still ends exactly where it
//   started (no step lost or doubled). For a tick or two its speed is off by the weight of the
//   taps that moved: 40 <-> 35 Hz within 25 % of the peak speed and 2 steps of the shapers'
//   paths, an M74 step (40 <-> 39.5 Hz) within 3 % and on the paths.
// - A plain tap swap while moving loses steps, so the first check can see a loss.
// - A quick stop (fts_flush) while a change is pending still installs it.
// - A change that would move Z/E's delay (Y at 12 Hz) is refused with 2.
// Build and run: make swap_test
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
static unsigned swap_wait_limit = 3000;
#define FTS_SWAP_WAIT swap_wait_limit
#include "fts_core.c"
#include "fts_shapers.h"

static long pos[4];
static int8_t dirs[4] = {1, 1, 1, 1};
const fts_block_t *fts_hook_next_block(void) { return 0; }
void fts_hook_block_done(void) {}
void fts_hook_set_dir(uint8_t axis, uint8_t negative) { dirs[axis] = negative ? -1 : 1; }
void fts_hook_step(uint8_t axis) { pos[axis] += dirs[axis]; }

// Y speed per produced tick in 1/256 step (what the shaper hands to the DDA)
static long vel[4000]; static int nvel;
static void tick(void)
{
    while (fts_produce()) {
        const fts_seg_t *s = &segq[(seg_head - 1) & (FTS_SEG_Q - 1)];
        if (nvel < 4000) vel[nvel++] = (s->dir & 2) ? -(long)s->mag[1] : (long)s->mag[1];
    }
    fts_tick_boundary();
    while (!fts_dda_event()) {}
}

// the motion: 27.3 Hz, 0.5 mm (86 mm/s); for the hand-over 5 Hz, 1.25 mm (39 mm/s, close to a
// steady speed over a shaper length: both shapers pass it alike, so a dip or burst shows)
static double mot_hz = 27.3;
static uint16_t mot_amp = 50 * 256;
static int fail;

#define N 1500
#define ASK 300 // the change is asked for here, while Y moves
#define PAUSE 600 // Y ramps down here, stands still from ~670 to 900
#define AGAIN 900
// change 0: none, 1: fts_set_taps_live, 2: plain swap of the taps
static long run(float f0, float f1, int change, long *trace, int *swapped_at)
{
    fts_init();
    memset(pos, 0, sizeof(pos));
    for (int a = 0; a < 4; ++a) dirs[a] = 1; // fts_init() starts all directions positive
    fts_taps_t t[FTS_NUM_AXIS], t2[FTS_NUM_AXIS];
    fts_compute_taps(2, 50, 2, f0, 0.1f, t);
    fts_set_taps(t);
    fts_compute_taps(2, 50, 2, f1, 0.1f, t2);
    const uint16_t dph = (uint16_t)(mot_hz * 65.536), amp = mot_amp;
    if (swapped_at) *swapped_at = -1;
    nvel = 0;
    for (int i = 0; i < N; ++i) {
        if (i == 0 || i == AGAIN) fts_excite(1, dph, amp);
        if (i == PAUSE || i == N - 300) fts_excite(1, dph, 0);
        if (i == ASK && change == 1 && fts_set_taps_live(t2) != 1) { printf("FAIL live change refused\n"); exit(1); }
        if (i == ASK && change == 2) taps[1] = t2[1];
        tick();
        if (swapped_at && *swapped_at < 0 && i >= ASK && swap_age[1] != SWAP_PEND) *swapped_at = i;
        if (trace) trace[i] = pos[1];
    }
    for (int i = 0; i < 300 || fts_busy(); ++i) tick();
    if (memcmp(&taps[1], &t2[1], sizeof(t2[1])) && change) { printf("FAIL the new taps were not taken\n"); exit(1); }
    if (pos[1] != fts_position[1]) { printf("FAIL steps %ld, position %ld\n", pos[1], (long)fts_position[1]); exit(1); }
    return pos[1];
}


// hand-over while moving (no pause within the wait)
static void handover(float f0, float f1, double vlimit, long plimit)
{
    static long a[N], b[N], c[N], va[4000], vb[4000];
    swap_wait_limit = 3000;
    run(f0, f0, 0, a, 0); memcpy(va, vel, sizeof(va));
    run(f1, f1, 0, b, 0); memcpy(vb, vel, sizeof(vb));
    const int nv = nvel;
    swap_wait_limit = 20;
    int at;
    const long end = run(f0, f1, 1, c, &at);
    swap_wait_limit = 3000;
    long out = 0, vout = 0, vpeak = 0;
    for (int i = 1; i < N; ++i) {
        const long lo = a[i] < b[i] ? a[i] : b[i], hi = a[i] < b[i] ? b[i] : a[i];
        const long o = c[i] < lo ? lo - c[i] : c[i] > hi ? c[i] - hi : 0;
        if (o > out) out = o;
    }
    // the speed the shaper hands on, per tick, against both plain runs
    for (int i = 0; i < nv && i < nvel; ++i) {
        const long lo = va[i] < vb[i] ? va[i] : vb[i], hi = va[i] < vb[i] ? vb[i] : va[i];
        const long o = vel[i] < lo ? lo - vel[i] : vel[i] > hi ? vel[i] - hi : 0;
        if (o > vout) vout = o;
        if (labs(va[i]) > vpeak) vpeak = labs(va[i]);
    }
    const double rel = 100.0 * vout / vpeak;
    printf("hand-over %.1f -> %.1f Hz at tick %d: ends %ld steps off, at most %ld steps off the shapers' paths, "
           "speed at most %.1f %% of the peak speed outside theirs\n", f0, f1, at, end, out, rel);
    if (end) { printf("FAIL hand-over lost steps\n"); fail = 1; }
    if (at < ASK || at > ASK + 25) { printf("FAIL hand-over not started after the wait\n"); fail = 1; }
    if (out > plimit) { printf("FAIL hand-over more than %ld steps off the shapers' paths\n", plimit); fail = 1; }
    if (rel > vlimit) { printf("FAIL hand-over speed jump over %.0f %%\n", vlimit); fail = 1; }
}

int main(void)
{
    static long a[N], b[N], c[N];
    // the change waits for the pause and then has no effect on the motion
    run(40, 40, 0, a, 0);
    run(35, 35, 0, b, 0);
    int at;
    const long end = run(40, 35, 1, c, &at);
    long before = 0, after = 0;
    for (int i = 0; i < AGAIN; ++i) if (labs(c[i] - a[i]) > before) before = labs(c[i] - a[i]);
    for (int i = AGAIN; i < N; ++i) if (labs((c[i] - c[AGAIN - 1]) - (b[i] - b[AGAIN - 1])) > after) after = labs((c[i] - c[AGAIN - 1]) - (b[i] - b[AGAIN - 1]));
    printf("change in the pause (tick %d): ends %ld steps off; differs from the old shaper's run before by %ld, "
           "from the new one's after by %ld steps\n", at, end, before, after);
    if (end || before || after) { printf("FAIL change in the pause\n"); fail = 1; }
    if (at < PAUSE || at > AGAIN) { printf("FAIL change not made in the pause\n"); fail = 1; }
    // the weight of the taps that moved: a big step moves whole taps (about 17 % of the speed for
    // a tick, 2 steps at 39 mm/s), an M74 step (0.5 Hz) a small part of one
    mot_hz = 5; mot_amp = 32000;
    handover(40, 35, 25, 2);
    handover(35, 40, 25, 2);
    handover(40, 39.5f, 3, 0);
    handover(39.5f, 40, 3, 0);
    mot_hz = 27.3; mot_amp = 50 * 256;
    const long plain = run(40, 35, 2, 0, 0);
    printf("plain swap while moving: ends %ld steps off\n", plain);
    if (!plain) { printf("FAIL plain swap kept the steps: the test can't see a loss\n"); fail = 1; }
    // a quick stop (fts_flush) while the change is pending: the new taps still take effect
    {
        fts_taps_t t0[FTS_NUM_AXIS], t1[FTS_NUM_AXIS];
        fts_init();
        fts_compute_taps(2, 50, 2, 40, 0.1f, t0); fts_set_taps(t0);
        fts_compute_taps(2, 50, 2, 39.5f, 0.1f, t1);
        fts_excite(1, (uint16_t)(27.3 * 65.536), 50 * 256);
        for (int i = 0; i < 100; ++i) tick();
        if (fts_set_taps_live(t1) != 1) { printf("FAIL live change refused\n"); fail = 1; }
        fts_flush();
        const int kept = !memcmp(&taps[1], &t1[1], sizeof(t1[1]));
        printf("quick stop with a change pending: new taps %s\n", kept ? "taken" : "LOST");
        if (!kept) fail = 1;
    }
    fts_taps_t t[FTS_NUM_AXIS];
    fts_init();
    fts_compute_taps(2, 50, 2, 40, 0.1f, t); fts_set_taps(t);
    fts_compute_taps(2, 50, 2, 12, 0.1f, t);
    if (fts_set_taps_live(t) != 2) { printf("FAIL change that moves Z/E's delay not refused\n"); fail = 1; }
    printf("live shaper change: %s\n", fail ? "FAILED" : "ok");
    return fail;
}
