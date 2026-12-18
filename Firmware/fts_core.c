// Fixed-time-slice stepping core with integer FIR input shaping. See fts_core.h / README.md.
#if defined(FTS_STEPPER) || defined(FTS_STANDALONE)
#include "fts_core.h"
#include <string.h>

#ifdef __AVR__
#include <avr/interrupt.h>
#include <util/atomic.h>
#define FTS_ATOMIC ATOMIC_BLOCK(ATOMIC_RESTORESTATE)
#else
#define FTS_ATOMIC
#endif

#ifndef FTS_STEPPER
volatile int32_t fts_position[FTS_NUM_AXIS];
#endif
int32_t fts_gen_position[FTS_NUM_AXIS];
static volatile uint8_t gen_frozen;
static volatile uint8_t gen_busy; // a block is being executed (read by fts_busy from the main thread)

// ------------------------------------------------------------------------------------------
// Stage 1: generator. Turns trapezoid blocks into exact step counts per tick.
// ------------------------------------------------------------------------------------------
enum { PH_ACC = 0, PH_CRUISE = 1, PH_DEC = 2, PH_NONE = 3 };

static struct {
    const fts_block_t *b;
    uint8_t  phase;
    uint32_t phase_left;   // dominant steps left in this phase
    uint32_t rate;         // current dominant rate, steps/tick in 8.16 fixed point
    uint32_t rate_nom;
    uint32_t rate_fin;
    uint32_t acc;          // steps/tick^2 in 8.16
    uint16_t frac;         // carried fraction of a dominant step (.16)
    int32_t  bres[FTS_NUM_AXIS];
} g;

// steps/s -> steps/tick in 8.16 (x 65.536)
static inline uint32_t rate_to_fix(uint32_t sps)
{
    uint32_t r = (sps * 16777ul) >> 8;
    const uint32_t lim = (uint32_t)FTS_MAX_RATE << 16;
    return r > lim ? lim : r;
}

static void gen_next_phase(void)
{
    const fts_block_t *b = g.b;
    for (;;) {
        ++g.phase;
        if (g.phase == PH_CRUISE) {
            g.phase_left = b->decelerate_after - b->accelerate_until;
            if (g.phase_left) { g.rate = g.rate_nom; return; }
        } else if (g.phase == PH_DEC) {
            g.phase_left = b->step_event_count - b->decelerate_after;
            if (g.phase_left) return;
        } else {
            g.b = 0;
            gen_busy = 0;
            fts_hook_block_done();
            return;
        }
    }
}

static uint8_t gen_load_block(void)
{
    const fts_block_t *b = fts_hook_next_block();
    if (!b) return 0;
    g.b = b;
    gen_busy = 1;
    g.rate = rate_to_fix(b->initial_rate);
    g.rate_nom = rate_to_fix(b->nominal_rate);
    g.rate_fin = rate_to_fix(b->final_rate);
    g.acc = b->acceleration_rate >> 7;
    g.frac = 0;
    int32_t init = -(int32_t)(b->step_event_count >> 1);
    for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) g.bres[a] = init;
    g.phase = PH_ACC;
    g.phase_left = b->accelerate_until;
    if (!g.phase_left) { g.phase = PH_ACC; gen_next_phase(); }
    return g.b != 0;
}

// Distribute n dominant steps over the axes (bulk Bresenham, exact).
static void gen_emit(uint8_t n, int8_t *d)
{
    const fts_block_t *b = g.b;
    const uint32_t cnt = b->step_event_count;
    for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) {
        uint32_t s = b->steps[a];
        if (!s) continue;
        uint8_t k;
        if (s == cnt) {
            k = n;
        } else {
            int32_t c = g.bres[a] + (int32_t)(s * n);
            k = 0;
            while (c > 0) { c -= (int32_t)cnt; ++k; }
            g.bres[a] = c;
        }
        if (b->direction_bits & (1 << a)) d[a] -= (int8_t)k; else d[a] += (int8_t)k;
    }
}

// x * f / 256 with f in 0..256
static inline uint32_t scale8(uint32_t x, uint16_t f)
{
    return f >= 256 ? x : (x * f) >> 8;
}

// Generate the step counts of one tick. tf = fraction of the tick still to fill (0..256).
static void gen_tick(int8_t *d)
{
    uint16_t tf = 256;
    uint8_t guard = 12; // bounds the work per tick; leftover time is simply not used
    while (tf && guard--) {
        if (!g.b && !gen_load_block()) return;
        // rate at the end of this (partial) tick
        uint32_t dv = scale8(g.acc, tf);
        uint32_t r1 = g.rate;
        if (g.phase == PH_ACC) {
            r1 += dv;
            if (r1 > g.rate_nom) r1 = g.rate_nom;
        } else if (g.phase == PH_DEC) {
            r1 = (r1 > dv + g.rate_fin) ? r1 - dv : g.rate_fin;
        }
        // distance by the midpoint rule: exact for constant acceleration
        uint32_t dist = scale8((g.rate + r1) >> 1, tf);
        uint32_t adv = dist + g.frac;
        uint32_t n = adv >> 16;
        if (n < g.phase_left) {
            g.phase_left -= n;
            g.frac = (uint16_t)adv;
            g.rate = r1;
            if (n) gen_emit((uint8_t)n, d);
            return;
        }
        // The phase ends inside this tick: emit what is left of it and work out how much of
        // the tick that took, so the next phase / block gets the remaining time.
        uint8_t k = (uint8_t)g.phase_left;
        uint32_t need = ((uint32_t)k << 16) - g.frac; // <= dist
        uint32_t den = dist;
        while (den >= 256) { den >>= 1; need >>= 1; }
        uint16_t used = den ? (uint16_t)((uint16_t)need * tf / (uint8_t)den) : tf;
        // (need<=255, tf<=256: the product fits in 16 bits)
        if (used > tf) used = tf;
        if (g.phase == PH_ACC || g.phase == PH_DEC) {
            // speed reached at the phase boundary
            uint32_t dvu = scale8(g.acc, used);
            if (g.phase == PH_ACC) { g.rate += dvu; if (g.rate > g.rate_nom) g.rate = g.rate_nom; }
            else g.rate = (g.rate > dvu + g.rate_fin) ? g.rate - dvu : g.rate_fin;
        }
        gen_emit(k, d);
        g.frac = 0;
        tf -= used;
        gen_next_phase();
    }
}

// ------------------------------------------------------------------------------------------
// Stage 2: delay lines + FIR (the input shaper), Stage 3: segment queue
// ------------------------------------------------------------------------------------------
static int8_t     hist[FTS_NUM_AXIS][FTS_HIST];
static uint8_t    hist_head;
static volatile uint8_t hist_busy; // ticks until the delay lines are known to be empty
static fts_taps_t taps[FTS_NUM_AXIS];

static fts_seg_t        segq[FTS_SEG_Q];
static volatile uint8_t seg_head, seg_tail; // head: producer writes, tail: ISR reads

uint8_t fts_produce(void)
{
    uint8_t head = seg_head;
    uint8_t next = (head + 1) & (FTS_SEG_Q - 1);
    if (next == seg_tail) return 0;
    // completely idle: nothing in the delay lines and no block waiting -> produce nothing
    if (!g.b && !hist_busy && (gen_frozen || !gen_load_block())) return 0;

    int8_t d[FTS_NUM_AXIS] = {0, 0, 0, 0};
    if (!gen_frozen) gen_tick(d);

    uint8_t h = (hist_head + 1) & (FTS_HIST - 1);
    hist_head = h;
    fts_seg_t *s = &segq[head];
    uint8_t dir = 0;
    uint8_t any = 0;
    for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) {
        hist[a][h] = d[a];
        if (d[a]) { any = 1; fts_gen_position[a] += d[a]; }
        const fts_tap_t *tp = taps[a].tap;
        const int8_t *hb = hist[a];
        uint8_t nt = taps[a].ntaps;
        int16_t acc = 0;
        do {
            acc += (int16_t)hb[(uint8_t)(h - tp->delay) & (FTS_HIST - 1)] * (int16_t)tp->weight;
            ++tp;
        } while (--nt);
        if (acc < 0) { dir |= (uint8_t)(1 << a); acc = -acc; }
        s->mag[a] = (uint16_t)acc;
    }
    s->dir = dir;
    // Motion entered now has left the delay lines after FTS_HIST ticks and the queue and the
    // DDA after FTS_SEG_Q more.
    if (any) hist_busy = FTS_HIST + FTS_SEG_Q; else if (hist_busy) hist_busy = hist_busy - 1;
    seg_head = next;
    return 1;
}

// ------------------------------------------------------------------------------------------
// Stage 4: fixed-rate DDA. The per-event fast path is fts_dda_event() in the header; this is
// the once-per-tick part.
// ------------------------------------------------------------------------------------------
fts_dda_t fts_dda;

static void dda_fold_position(void)
{
    for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) {
        uint8_t n = fts_dda.done[a];
        if (!n) continue;
        fts_dda.done[a] = 0;
        if (fts_dda.dir & (1 << a)) fts_position[a] -= n; else fts_position[a] += n;
    }
}

uint8_t fts_tick_boundary(void)
{
    dda_fold_position();
    uint8_t tail = seg_tail;
    if (tail == seg_head) return 1; // nothing queued: idle for a tick, no steps are lost
    const fts_seg_t *s = &segq[tail];
    uint8_t act = 0;
    uint8_t ndir = s->dir;
    for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) {
        uint16_t m = s->mag[a];
        fts_dda.mag[a] = m;
        if (m) {
            act = 1;
            uint8_t bit = (uint8_t)(1 << a);
            if ((ndir ^ fts_dda.dir) & bit) {
                fts_dda.dir ^= bit;
                fts_dda.cnt[a] = 4095 - fts_dda.cnt[a]; // mirror the sub-step phase: exact reversal
                fts_hook_set_dir(a, ndir & bit);
            }
        }
    }
    seg_tail = (tail + 1) & (FTS_SEG_Q - 1);
    if (!act) return 1;
    fts_dda.sub = FTS_SUB;
    return 0;
}

// ------------------------------------------------------------------------------------------
uint8_t fts_busy(void)
{
    return gen_busy || hist_busy;
}

uint8_t fts_pipeline_busy(void)
{
    return hist_busy;
}

uint8_t fts_set_taps(const fts_taps_t t[FTS_NUM_AXIS])
{
    if (fts_busy()) return 0;
    memcpy(taps, t, sizeof(taps));
    return 1;
}

void fts_flush(void)
{
    FTS_ATOMIC {
        seg_tail = seg_head;
        memset(fts_dda.mag, 0, sizeof(fts_dda.mag));
        fts_dda.sub = 0;
        dda_fold_position();
    }
    memset(hist, 0, sizeof(hist));
    hist_busy = 0;
    if (g.b) { g.b = 0; gen_busy = 0; fts_hook_block_done(); }
    FTS_ATOMIC { for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) fts_gen_position[a] = fts_position[a]; }
}

void fts_freeze(uint8_t on)
{
    gen_frozen = on;
}

void fts_init(void)
{
    memset(&g, 0, sizeof(g));
    memset(&fts_dda, 0, sizeof(fts_dda));
    memset(hist, 0, sizeof(hist));
    hist_head = 0; hist_busy = 0; gen_busy = 0; gen_frozen = 0;
    seg_head = seg_tail = 0;
    for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) {
        fts_dda.cnt[a] = 2048;
        // pass-through: weight 256 at zero delay (stored as 2 x 128)
        taps[a].ntaps = 2;
        taps[a].tap[0].delay = taps[a].tap[1].delay = 0;
        taps[a].tap[0].weight = taps[a].tap[1].weight = 128;
    }
}
#endif // FTS_STEPPER || FTS_STANDALONE
