// Host test of fts_set_taps_live() (FTS_EXCITE): the Y shaper changes while printing (M74).
// Y shakes (fts_excite) with MZV X 50 Hz, stops for 300 ms, shakes again. The change to the other
// Y shaper is asked for while Y moves.
// - It waits for the pause and swaps the taps there: the motion is exactly the old shaper's up to
//   the pause and exactly the new shaper's after it.
// - With no pause it keeps waiting: the motion is exactly the old shaper's, and the change is made
//   when Y stops at the end.
// - A plain tap swap while moving loses steps, so the first check can see a loss.
// - A quick stop (fts_flush) while a change is pending still installs it.
// - A change that would move Z/E's delay (Y at 12 Hz) is refused with 2.
// Build and run: make swap_test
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

static void tick(void)
{
    while (fts_produce()) {}
    ev_tick_steps();
}

// the motion: 27.3 Hz, 0.5 mm (86 mm/s), with or without the pause
static const double mot_hz = 27.3;
static const uint16_t mot_amp = 50 * 256;
static int pause_on = 1;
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
    fts_taps_t t[FTS_NUM_AXIS], t2[FTS_NUM_AXIS];
    fts_compute_taps(2, 50, 2, f0, 0.1f, t);
    fts_set_taps(t);
    fts_compute_taps(2, 50, 2, f1, 0.1f, t2);
    const uint16_t dph = (uint16_t)(mot_hz * 65.536), amp = mot_amp;
    if (swapped_at) *swapped_at = -1;
    for (int i = 0; i < N; ++i) {
        if (i == 0 || (pause_on && i == AGAIN)) fts_excite(1, dph, amp);
        if ((pause_on && i == PAUSE) || i == N - 300) fts_excite(1, dph, 0);
        if (i == ASK && change == 1 && fts_set_taps_live(t2) != 1) { printf("FAIL live change refused\n"); exit(1); }
        if (i == ASK && change == 2) taps[1] = t2[1];
        tick();
        if (swapped_at && *swapped_at < 0 && i >= ASK && !swap_pend[1]) *swapped_at = i;
        if (trace) trace[i] = pos[1];
    }
    for (int i = 0; i < 300 || fts_busy(); ++i) tick();
    if (memcmp(&taps[1], &t2[1], sizeof(t2[1])) && change) { printf("FAIL the new taps were not taken\n"); exit(1); }
    if (pos[1] != fts_position[1]) { printf("FAIL steps %ld, position %ld\n", pos[1], (long)fts_position[1]); exit(1); }
    return pos[1];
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
    // no pause: the change waits, the motion stays the old shaper's, and it is made at the stop
    pause_on = 0;
    run(40, 40, 0, a, 0);
    const long end2 = run(40, 35, 1, c, &at);
    long diff = 0;
    for (int i = 0; i < N; ++i) if (labs(c[i] - a[i]) > diff) diff = labs(c[i] - a[i]);
    printf("change with no pause: made at tick %d (Y stops at %d), ends %ld steps off, differs from the "
           "old shaper's run by %ld steps\n", at, N - 300, end2, diff);
    if (end2 || diff) { printf("FAIL change with no pause touched the motion\n"); fail = 1; }
    if (at >= 0 && at < N - 300) { printf("FAIL change made while Y moved\n"); fail = 1; }
    pause_on = 1;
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
