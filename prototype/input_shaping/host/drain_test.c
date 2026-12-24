// Host test of the wait at the end of a move with FTS_HOMING: fts_busy() counts a delay line up to the
// longest tap in use, not in full, so motion that every tap has read stays in the line. It must never
// come out again:
// - each move ends on the exact step and is over within the longest tap, not after FTS_HIST ticks;
// - a longer shaper set right after a move (M960) does not read that move once more;
// - nor does one set live (M74) after a move, and the next start takes it at once;
// - with pressure advance the wait covers the averaging window: E ends exactly, the advance back at 0.
// Build and run: make drain_test
#include <stdio.h>
#include <stdlib.h>
#include "fts_core.c"
#include "fts_shapers.h"

static long pos[4], want[4];
static fts_block_t blk;
static int waiting, fail, pend_at_start; // a live change still waited after the first ticks of a move
const fts_block_t *fts_hook_next_block(void) { if (!waiting) return 0; waiting = 0; return &blk; }
void fts_hook_block_done(void) {}
void fts_hook_set_dir(uint8_t axis, uint8_t negative) { (void)axis; (void)negative; }
// One tick of the motors: the steps the tick boundary plans (fts_event_boundary) are counted at once.
static void ev_tick_steps(void)
{
    fts_ev_out_t o;
    if (fts_event_boundary(&o)) return;
    for (uint8_t a = 0; a < 4; ++a) pos[a] += ((o.dir >> a) & 1) ? -(long)o.n[a] : (long)o.n[a];
}

// A move of one axis at a constant rate; returns the ticks from the end of the block to rest.
static int move(uint8_t axis, uint32_t steps, uint32_t rate, uint8_t pa)
{
    memset(&blk, 0, sizeof(blk));
    blk.steps[axis] = steps; blk.step_event_count = steps;
    blk.decelerate_after = steps;
    blk.nominal_rate = blk.initial_rate = blk.final_rate = rate;
    blk.acceleration_rate = 1000; blk.pa = pa;
    want[axis] += steps;
    waiting = 1;
    int tail = 0;
    for (int i = 0; i < 5000 && (waiting || fts_busy()); ++i) {
        while (fts_produce()) {}
        if (!i) pend_at_start = swap_any;
        if (!gen_busy) ++tail;
        ev_tick_steps();
    }
    return tail;
}

static void init(uint8_t ty, float fy)
{
    fts_taps_t t[FTS_NUM_AXIS];
    fts_init();
    memset(pos, 0, sizeof(pos)); memset(want, 0, sizeof(want));
    for (int a = 0; a < 4; ++a) { fts_position[a] = fts_gen_position[a] = 0; }
    fts_compute_taps(2, 57, ty, fy, 0.1f, t);
    fts_set_taps(t);
}

static void ends(const char *what)
{
    int ok = 1;
    for (int a = 0; a < 4; ++a) ok &= pos[a] == want[a] && fts_position[a] == want[a];
    printf("%-52s X %ld Y %ld Z %ld E %ld %s\n", what, pos[0] - want[0], pos[1] - want[1], pos[2] - want[2],
           pos[3] - want[3], ok ? "exact" : "FAIL (steps off)");
    if (!ok) fail = 1;
}

int main(void)
{
    fts_taps_t t[FTS_NUM_AXIS];
    init(2, 40.4f);
    const int tx = move(0, 400, 20000, 0), ty = move(1, 400, 20000, 0);
    ends("moves of X and Y, MZV 57 / 40.4 Hz");
    printf("  over %d and %d ticks after their block\n", tx, ty);
    if (tx > 45 || ty > 45) { printf("FAIL the whole delay line is waited for\n"); fail = 1; }

    // every axis, then at once a longer shaper: Y at 15 Hz also moves the delay of Z and E
    for (uint8_t a = 0; a < 4; ++a) {
        init(2, 57);
        move(a, 400, 20000, 0);
        fts_compute_taps(2, 57, 2, 15, 0.1f, t);
        if (!fts_set_taps(t)) { printf("FAIL still busy\n"); fail = 1; }
        for (uint8_t b = 0; b < 4; ++b) move(b, 300, 20000, 0);
        char s[64]; snprintf(s, sizeof(s), "move of %c, longer shaper, more moves", "XYZE"[a]);
        ends(s);
    }

    // the same change live, after the move is over
    init(2, 57);
    move(1, 400, 20000, 0);
    fts_compute_taps(2, 57, 2, 40, 0.1f, t);
    if (fts_set_taps_live(t) != 1) { printf("FAIL live change refused\n"); fail = 1; }
    move(1, 300, 20000, 0);
    if (pend_at_start || memcmp(&taps[1], &t[1], sizeof(t[1]))) { printf("FAIL live change not made at the start from rest\n"); fail = 1; }
    ends("move of Y, longer shaper live, move of Y");

    // pressure advance: the largest window, K up to 1 s (its rate is limited) and one too small for a step
    static const int ks[] = {1, 500, 10000};
    for (int j = 0; j < 3; ++j) {
        const int k = ks[j];
        init(2, 40.4f);
        fts_set_pa(k);
        for (int i = 0; i < 3; ++i) move(3, 200, 2000, 1);
        char s[64]; snprintf(s, sizeof(s), "three moves of E, pressure advance K %g s", k / 1e4);
        ends(s);
        if (pa_given || pa_win_sum || pa_sum_a || pa_sum_b) { printf("FAIL advance left over\n"); fail = 1; }
    }
    printf("end of a move: %s\n", fail ? "FAILED" : "ok");
    return fail;
}
