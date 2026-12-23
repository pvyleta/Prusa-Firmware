// Host harness: runs fts_core over a block table and writes every step with its time.
// usage: sim <typeX> <freqX> <typeY> <freqY> <out.csv>
#include <stdio.h>
#include <stdlib.h>
#include "fts_core.h"
#include "fts_shapers.h"
#define TEST_PROGMEM
#include BLOCKS_H
#ifdef FTS_HC_GATE_TEST
#include "hc_gate_setup.h"
#endif

static unsigned blk_idx;
static FILE *out;
static unsigned long now; // in DDA event periods (1/16 ms)
static long steps_out[4];

const fts_block_t *fts_hook_next_block(void) { return blk_idx < TEST_NBLOCKS ? &test_blocks[blk_idx] : 0; }
void fts_hook_block_done(void) { ++blk_idx; }

static uint8_t dirs;
void fts_hook_set_dir(uint8_t axis, uint8_t negative) { if (negative) dirs |= 1 << axis; else dirs &= ~(1 << axis); }
void fts_hook_step(uint8_t axis)
{
    int d = (dirs >> axis) & 1 ? -1 : 1;
    steps_out[axis] += d;
    fprintf(out, "%lu,%u,%d\n", now, axis, d);
}

#ifdef FTS_FINE
// times in DDA event periods with a fraction: the step falls in the slot after this event.
// Fourth column: 1 for a step on the grid (axis at FTS_FINE_FAST or faster), 0 for a timed one.
static void fine_step(uint8_t axis, uint8_t off, uint8_t n, uint8_t direct)
{
    int d = (fts_dda.dir >> axis) & 1 ? -1 : 1;
    for (uint8_t i = 0; i < n; ++i) {
        steps_out[axis] += d;
        fprintf(out, "%.4f,%u,%d,%u\n", now + 1 + off / 125.0, axis, d, direct);
    }
}
#endif

int main(int argc, char **argv)
{
    if (argc < 6) return 2;
    fts_taps_t taps[FTS_NUM_AXIS];
    fts_init();
    uint8_t ok = fts_compute_taps(atoi(argv[1]), atof(argv[2]), atoi(argv[3]), atof(argv[4]), 0.1f, taps);
    // FTS_BOOT_TAPS: keep the taps fts_init() sets (a printer with no shaper stored)
    if (getenv("FTS_BOOT_TAPS")) ok = 1;
    else if (!ok || !fts_set_taps(taps)) { fprintf(stderr, "bad shaper\n"); return 1; }
    // pressure advance K in 1/10000 s (M900 K0.05 = 500)
    if (getenv("FTS_PA_K")) fts_set_pa((uint16_t)atoi(getenv("FTS_PA_K")));
    // FTS_PA_HALF_AT=h0,tick,h1: pressure advance triangle half width h0 (M572 W), h1 asked for
    // from that tick on (taken over once no advanced E is in the window)
    unsigned pa_h1 = 0; unsigned long pa_at = 0, nt = 0;
    if (getenv("FTS_PA_HALF_AT")) {
        unsigned h0 = 0;
        sscanf(getenv("FTS_PA_HALF_AT"), "%u,%lu,%u", &h0, &pa_at, &pa_h1);
        fts_set_pa_half((uint8_t)h0);
    }
#ifdef FTS_HC_GATE_TEST
    hc_gate_setup();
#endif
    for (int a = 0; a < 4; ++a) {
        fprintf(stderr, "taps[%d]:", a);
        for (int j = 0; j < taps[a].ntaps; ++j) fprintf(stderr, " %u@%u", taps[a].tap[j].weight, taps[a].tap[j].delay);
        fprintf(stderr, "\n");
    }
    out = fopen(argv[5], "w");
    unsigned idle = 0;
    // Same schedule as the AVR wiring: an event every 1/16 ms while moving; at the end of a
    // tick the next slice is loaded, and an idle tick waits a whole millisecond.
    while (idle < 200) {
        while (fts_produce()) { if (pa_at && ++nt == pa_at) fts_set_pa_half((uint8_t)pa_h1); }
#ifdef FTS_EVENT
        {
            // event-driven: the steps of a whole tick at their exact times (in DDA periods)
            fts_ev_out_t o;
            if (fts_event_boundary(&o)) { now += FTS_SUB; idle = (fts_busy() || blk_idx < TEST_NBLOCKS) ? 0 : idle + 1; continue; }
            idle = 0;
            for (uint8_t a = 0; a < 4; ++a) {
                const int d = (o.dir >> a) & 1 ? -1 : 1;
                uint32_t t = o.t1[a];
#ifdef FTS_HARMONICS
                // as the step interrupt: the table step of each step moves the next one
                uint8_t j = a < FTS_HC_AXES ? o.j[a] : 0;
                const uint16_t q = a < FTS_HC_AXES ? o.q[a] : 0;
#endif
                for (uint8_t k = 0; k < o.n[a]; ++k) {
                    steps_out[a] += d;
                    fprintf(out, "%.5f,%u,%d,0\n", now + (int32_t)t / 32000.0, a, d);
                    t += o.dt[a];
#ifdef FTS_HARMONICS
                    if (q) { t -= (uint32_t)(fts_hc_dd[a][j] + 32) * q; j = (uint8_t)(j + (d < 0 ? -1 : 1)) & 31; }
#endif
                }
            }
            now += FTS_SUB;
            continue;
        }
#endif
#ifdef FTS_FINE
        // exact step times: the DDA event works one slot ahead (see fts_core.h)
        fts_fine_out_t fo; fo.mask = fo.dmask = 0;
        const uint8_t end = fts_dda_event_fine(&fo);
        for (uint8_t a = 0; a < 2; ++a) {
            if (fo.mask & (1 << a)) fine_step(a, fo.off[a], fo.n[a], 0);
            if (fo.dmask & (1 << a)) fine_step(a, 0, fo.n[a], 1);
        }
        if (end) {
#else
        if (fts_dda_event()) {
#endif
            if (fts_tick_boundary()) { now += FTS_SUB; idle = (fts_busy() || blk_idx < TEST_NBLOCKS) ? 0 : idle + 1; continue; }
            idle = 0;
        }
        now += 1;
    }
    fclose(out);
    int bad = 0;
    for (int a = 0; a < 4; ++a) {
        if (steps_out[a] != test_final_pos[a] || fts_position[a] != test_final_pos[a]) bad = 1;
        fprintf(stderr, "axis %d: emitted %ld, position %ld, expected %ld\n", a, steps_out[a], (long)fts_position[a], (long)test_final_pos[a]);
    }
    fprintf(stderr, "%s, %.3f s of motion\n", bad ? "STEP COUNT MISMATCH" : "step counts exact", now / 16000.0);
    return bad;
}
