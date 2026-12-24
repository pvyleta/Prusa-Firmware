// Fixed-time-slice stepping core with integer FIR input shaping. See fts_core.h / README.md.
#if defined(FTS_STEPPER) || defined(FTS_STANDALONE)
#include "fts_core.h"
#include "bglend.h"
#include <string.h>

#ifdef __AVR__
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <util/atomic.h>
#define FTS_ATOMIC ATOMIC_BLOCK(ATOMIC_RESTORESTATE)
#else
#define FTS_ATOMIC
#define PROGMEM
#define pgm_read_byte(p) (*(p))
#define pgm_read_word(p) (*(p))
#endif

// a * b, 16 x 16 -> 32 bits, unsigned: inline with four MUL on the AVR (18 cycles), where gcc
// calls __umulhisi3 (about 30 cycles with the call), which also makes the caller save registers
#ifdef __AVR__
static inline __attribute__((always_inline)) uint32_t fts_mul16(uint16_t a, uint16_t b)
{
    uint32_t r;
    __asm__("mul  %A1, %A2\n\t"
            "movw %A0, r0\n\t"
            "mul  %B1, %B2\n\t"
            "movw %C0, r0\n\t"
            "mul  %A1, %B2\n\t"
            "add  %B0, r0\n\t"
            "adc  %C0, r1\n\t"
            "clr  r1\n\t"           // (leaves the carry)
            "adc  %D0, r1\n\t"
            "mul  %B1, %A2\n\t"
            "add  %B0, r0\n\t"
            "adc  %C0, r1\n\t"
            "clr  r1\n\t"
            "adc  %D0, r1"
            : "=&r"(r) : "r"(a), "r"(b));
    return r;
}
// a * b, 8 x 16 -> 24 bits, unsigned: two MUL (gcc widens it to 16 x 16 or 24 x 24 bits)
static inline __attribute__((always_inline)) uint32_t fts_mul8x16(uint8_t a, uint16_t b)
{
    uint32_t r;
    __asm__("mul  %1, %A2\n\t"
            "movw %A0, r0\n\t"
            "mul  %1, %B2\n\t"
            "clr  %C0\n\t"
            "clr  %D0\n\t"
            "add  %B0, r0\n\t"
            "adc  %C0, r1\n\t"
            "clr  r1"
            : "=&r"(r) : "r"(a), "r"(b));
    return r;
}
// x << 1, written out: gcc -Os makes a loop of a constant shift of 16 bits by more than one place
static inline __attribute__((always_inline)) uint16_t fts_shl1(uint16_t x)
{
    __asm__("lsl %A0\n\trol %B0" : "+r"(x));
    return x;
}
#else
static inline uint32_t fts_mul16(uint16_t a, uint16_t b) { return (uint32_t)a * b; }
static inline uint32_t fts_mul8x16(uint8_t a, uint16_t b) { return (uint32_t)a * b; }
static inline uint16_t fts_shl1(uint16_t x) { return (uint16_t)(x << 1); }
#endif

#ifndef FTS_STEPPER
volatile int32_t fts_position[FTS_NUM_AXIS];
#endif
BG_LEND int32_t fts_gen_position[FTS_NUM_AXIS];
static volatile uint8_t gen_frozen;
static volatile uint8_t gen_busy; // a block is being executed (read by fts_busy from the main thread)

// ------------------------------------------------------------------------------------------
// Stage 1: generator. Turns trapezoid blocks into the distance per tick and axis, in 1/256 step.
// ------------------------------------------------------------------------------------------
// Phases of the trapezoid. gen_next_phase() ends the block when it steps past PH_DEC.
enum { PH_ACC = 0, PH_CRUISE = 1, PH_DEC = 2 };

BG_LEND static struct {
    const fts_block_t *block; // the block being generated, NULL between blocks
    uint8_t  phase;
    uint32_t phase_left;   // dominant steps left in this phase
    uint32_t rate;         // current dominant rate, steps/tick in 8.16 fixed point
    uint32_t rate_nom;     // nominal and final rate, same unit
    uint32_t rate_fin;
    uint32_t acc;          // steps/tick^2 in 8.16
    uint16_t frac;         // carried fraction of a dominant step (.16)
    // The other axes follow the dominant one by a ratio, in 1/256 step:
    uint32_t ratio[FTS_NUM_AXIS];  // steps[a] / step_event_count as a 0.24 fraction, rounded down
    uint16_t rem[FTS_NUM_AXIS];    // 1/256 steps of this block not handed on yet, modulo 65536
    uint16_t carry[FTS_NUM_AXIS];  // fraction of 1/256 step not handed on yet (x/65536)
    uint16_t adv8;                 // dominant axis: 1/256 steps made in the tick being built
    uint8_t  fprev;                // dominant axis: fraction of a step (x/256) already counted in
    uint8_t  pfrac[FTS_NUM_AXIS];  // fraction of a step (x/256) fts_gen_position leaves out
    uint8_t  full, part;           // bit per axis: it makes every step of the block / some of them
} gen;

// What the generator made in the tick being built, per axis, in 1/256 step.
static int16_t gen_d[FTS_NUM_AXIS];
// The E of the tick being built may be advanced: it comes from blocks with pressure advance only.
static uint8_t pa_tick;

// steps/s -> steps/tick in 8.16 (x 65.536)
static inline uint32_t rate_to_fix(uint32_t sps)
{
    uint32_t r = (sps * 16777ul) >> 8;
    const uint32_t lim = (uint32_t)FTS_MAX_RATE << 16;
    return r > lim ? lim : r;
}

// Hand on v/256 step of axis a in the tick being built; neg = the axis runs backwards.
static inline __attribute__((always_inline)) void gen_out(uint8_t a, uint16_t v, uint8_t neg)
{
    gen.rem[a] -= v;
    // whole steps for fts_gen_position
    const uint8_t t = gen.pfrac[a] + (uint8_t)v;
    gen.pfrac[a] = t;
    uint8_t w = (uint8_t)(v >> 8);
    if (t < (uint8_t)v) ++w;
    if (a == FTS_E && !gen.block->pa) pa_tick = 0;
    if (neg) { gen_d[a] -= (int16_t)v; fts_gen_position[a] -= w; }
    else     { gen_d[a] += (int16_t)v; fts_gen_position[a] += w; }
}

// st / cnt as a 0.24 fraction, rounded down; st < cnt. Once per block and axis.
static uint32_t gen_ratio(uint32_t st, uint32_t cnt)
{
    uint32_t q = 0;
    if (cnt < 0x10000UL) {
        // nearly always: 16 bit arithmetic is much cheaper on the AVR
        uint16_t r = (uint16_t)st;
        const uint16_t c = (uint16_t)cnt;
#ifdef __AVR__
        // the same loop written out: the quotient bits go in inverted through the carry
        // (about 14 cycles a bit, where gcc takes about 22)
        uint8_t i;
        __uint24 qi;
        __asm__("ldi  %[i], 24\n"
                "1:\n\t"
                "lsl  %A[r]\n\t"
                "rol  %B[r]\n\t"
                "brcs 2f\n\t"          // the top bit was set: r >= c
                "cp   %A[r], %A[c]\n\t"
                "cpc  %B[r], %B[c]\n\t"
                "brcs 3f\n"             // r < c: bit 0 (carry set)
                "2:\n\t"
                "sub  %A[r], %A[c]\n\t"
                "sbc  %B[r], %B[c]\n\t"
                "clc\n"                 // bit 1 (carry clear)
                "3:\n\t"
                "rol  %A[q]\n\t"
                "rol  %B[q]\n\t"
                "rol  %C[q]\n\t"
                "dec  %[i]\n\t"
                "brne 1b"
                : [r] "+r"(r), [q] "=&r"(qi), [i] "=&d"(i)
                : [c] "r"(c));
        q = (uint32_t)(__uint24)~qi;
#else
        for (uint8_t i = 24; i; --i) {
            const uint8_t top = (uint8_t)(r >> 15);
            r <<= 1; q <<= 1;
            if (top || r >= c) { r -= c; q |= 1; }
        }
#endif
    } else {
        uint32_t r = st;
        for (uint8_t i = 24; i; --i) {
            r <<= 1; q <<= 1;
            if (r >= cnt) { r -= cnt; q |= 1; }
        }
    }
    return q;
}

// One axis of gen_share(), inlined with a constant axis.
static inline __attribute__((always_inline)) void gen_share_axis(const uint8_t a, const fts_block_t *b, uint16_t dp, uint8_t dirs)
{
    (void)b;
    const uint8_t bit = (uint8_t)(1 << a);
    uint16_t v;
    if (gen.full & bit) {
        v = dp;
    } else {
        if (!(gen.part & bit)) return;
        // dp * ratio / 2^24, the lowest ratio byte only roughly: what gets lost here is
        // less than 1/65536 of 1/256 step per tick and comes out at the block end.
        const uint32_t ra = gen.ratio[a];
        uint32_t m = fts_mul16(dp, (uint16_t)(ra >> 8));
        m += (uint16_t)(fts_mul8x16((uint8_t)ra, dp) >> 8);
        m += gen.carry[a];
        gen.carry[a] = (uint16_t)m;
        v = (uint16_t)(m >> 16);
    }
    if (v) gen_out(a, v, dirs & (uint8_t)(1 << a));
}

// End of a tick inside a block: give every axis its share of what the dominant axis did.
// Without the fractions a speed of 2.8 steps per tick would leave the generator as
// 3, 3, 3, 2, ... steps, and that pattern is audible in the motors.
static void gen_share(void)
{
    const fts_block_t *b = gen.block;
    const uint8_t f8 = (uint8_t)(gen.frac >> 8);
    const uint16_t dp = gen.adv8 + f8 - gen.fprev; // never negative: the position only grows
    gen.adv8 = 0;
    gen.fprev = f8;
    if (!dp) return;
    // the four axes written out (a loop keeps its pointers on the stack)
    const uint8_t dirs = b->direction_bits;
    gen_share_axis(0, b, dp, dirs);
    gen_share_axis(1, b, dp, dirs);
    gen_share_axis(2, b, dp, dirs);
    gen_share_axis(3, b, dp, dirs);
}

static void gen_next_phase(void)
{
    const fts_block_t *b = gen.block;
    for (;;) {
        ++gen.phase;
        if (gen.phase == PH_CRUISE) {
            gen.phase_left = b->decelerate_after - b->accelerate_until;
            if (gen.phase_left) { gen.rate = gen.rate_nom; return; }
        } else if (gen.phase == PH_DEC) {
            gen.phase_left = b->step_event_count - b->decelerate_after;
            if (gen.phase_left) return;
        } else {
            // The block ends on whole steps: hand on all that is left of it. That is the part
            // of the current tick plus what rounding the ratio down has left behind.
            // (The count is kept modulo 65536: what is left is far less than that.)
            uint8_t dirs = b->direction_bits;
            for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a, dirs >>= 1) {
                if (gen.rem[a]) gen_out(a, gen.rem[a], dirs & 1);
            }
            gen.adv8 = 0;
            gen.fprev = 0;
            gen.block = 0;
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
    gen.block = b;
    gen_busy = 1;
    gen.rate = rate_to_fix(b->initial_rate);
    gen.rate_nom = rate_to_fix(b->nominal_rate);
    gen.rate_fin = rate_to_fix(b->final_rate);
    gen.acc = b->acceleration_rate >> 7;
    gen.frac = 0;
    gen.adv8 = 0;
    gen.fprev = 0;
    uint8_t full = 0, part = 0;
    for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) {
        const uint32_t st = b->steps[a];
        gen.rem[a] = (uint16_t)st << 8;
        gen.carry[a] = 0;
        // an axis that makes every step of the block needs no ratio (see gen_share)
        if (!st) continue;
        if (st == b->step_event_count) full |= (uint8_t)(1 << a);
        else { part |= (uint8_t)(1 << a); gen.ratio[a] = gen_ratio(st, b->step_event_count); }
    }
    gen.full = full; gen.part = part;
    gen.phase = PH_ACC;
    gen.phase_left = b->accelerate_until;
    if (!gen.phase_left) gen_next_phase();
    return gen.block != 0;
}

// x * f / 256 with f in 0..256
static inline uint32_t scale8(uint32_t x, uint16_t f)
{
    return f >= 256 ? x : (x * f) >> 8;
}

// Generate the motion of one tick into gen_d. tf = fraction of the tick still to fill (0..256).
static void gen_tick(void)
{
    uint16_t tf = 256;
    uint8_t guard = 12; // bounds the work per tick; leftover time is simply not used
    while (tf && guard--) {
        if (!gen.block && !gen_load_block()) return;
        // rate at the end of this (partial) tick
        uint32_t dv = scale8(gen.acc, tf);
        uint32_t r1 = gen.rate;
        if (gen.phase == PH_ACC) {
            r1 += dv;
            if (r1 > gen.rate_nom) r1 = gen.rate_nom;
        } else if (gen.phase == PH_DEC) {
            r1 = (r1 > dv + gen.rate_fin) ? r1 - dv : gen.rate_fin;
        }
        // distance by the midpoint rule: exact for constant acceleration
        uint32_t dist = scale8((gen.rate + r1) >> 1, tf);
        uint32_t adv = dist + gen.frac;
        uint32_t n = adv >> 16;
        if (n < gen.phase_left) {
            gen.phase_left -= n;
            gen.frac = (uint16_t)adv;
            gen.rate = r1;
            gen.adv8 += (uint16_t)n << 8;
            gen_share();
            return;
        }
        // The phase ends inside this tick: emit what is left of it and work out how much of
        // the tick that took, so the next phase / block gets the remaining time.
        uint8_t k = (uint8_t)gen.phase_left;
        uint32_t need = ((uint32_t)k << 16) - gen.frac; // <= dist
        uint32_t den = dist;
        while (den >= 256) { den >>= 1; need >>= 1; }
        uint16_t used = den ? (uint16_t)((uint16_t)need * tf / (uint8_t)den) : tf;
        // (need<=255, tf<=256: the product fits in 16 bits)
        if (used > tf) used = tf;
        if (gen.phase == PH_ACC || gen.phase == PH_DEC) {
            // speed reached at the phase boundary
            uint32_t dvu = scale8(gen.acc, used);
            if (gen.phase == PH_ACC) { gen.rate += dvu; if (gen.rate > gen.rate_nom) gen.rate = gen.rate_nom; }
            else gen.rate = (gen.rate > dvu + gen.rate_fin) ? gen.rate - dvu : gen.rate_fin;
        }
        gen.adv8 += (uint16_t)k << 8;
        gen.frac = 0;
        tf -= used;
        gen_next_phase();
    }
    if (gen.block) gen_share();
}

// ------------------------------------------------------------------------------------------
// Stage 2: delay lines + FIR (the input shaper), Stage 3: segment queue
// ------------------------------------------------------------------------------------------
// X and Y get the shaper; Z and E only a delay to the centre of the X/Y shapers (a pulse split
// between two ticks, so two taps), which needs a shorter line. E keeps the full length: the
// pressure advance window reaches FTS_PA_HALF ticks beyond its delay.
BG_LEND static int16_t    hist_xy[2][FTS_HIST];          // 1/256 step per tick
BG_LEND static int16_t    hist_z[FTS_HIST_ZE];
BG_LEND static int16_t    hist_e[FTS_HIST];
static uint8_t    hist_head;
static uint8_t    fir_rem[FTS_NUM_AXIS];        // part of the FIR sum not handed on yet (x/65536 step)
static volatile uint8_t hist_busy; // ticks until the delay lines are known to be empty
#ifdef FTS_HOMING
// Z without its delay (fts_z_direct()): a move of Z alone from rest, as homing and probing make them
// one after the other, would otherwise start a delay late and be waited for much longer still.
static uint8_t z_direct;
// Ticks after which motion entered now has left every delay line: the longest delay of the taps in
// use, plus one (tap_len_set()). The end of a move is waited for that long, not for the whole line.
static uint8_t tap_len;
#endif
BG_LEND static fts_taps_t taps[2];
static fts_tap_t  taps_ze[2][2];
#ifdef FTS_EXCITE
// A shaper change while moving (fts_set_taps_live). It waits until the axis has been still for the
// longer shaper (nothing in the part of its delay line either tap set reads, as at a layer change):
// then the taps are simply swapped, with no effect on the motion. Until then the old taps stay.
BG_LEND static fts_taps_t taps_new[2];                  // the new taps, until the pause comes
static uint8_t    swap_any;                     // a change is pending
static uint8_t    swap_pend[2];                 // the axis waits for its pause
static uint8_t    swap_end[2];                  // longest delay of both tap sets
static uint8_t    quiet[2];                     // ticks the axis has had no motion entered, up to 255
#endif

BG_LEND static fts_seg_t        segq[FTS_SEG_Q];
static volatile uint8_t seg_head, seg_tail; // head: producer writes, tail: ISR reads

// signed 8 x unsigned 8 bit, one MULSU (gcc makes a 16 x 16 bit multiply of it)
static inline __attribute__((always_inline)) int16_t fts_mulsu(int8_t x, uint8_t w)
{
#ifdef __AVR__
    int16_t r;
    __asm__("mulsu %1, %2\n\tmovw %0, r0\n\tclr r1" : "=r"(r) : "a"(x), "a"(w));
    return r;
#else
    return (int16_t)x * (int16_t)w;
#endif
}

// The shaper of X or Y: the weighted sum of its delay line, in 1/256 step per tick.
// A function of its own, so that the compiler keeps the loop in registers.
static __attribute__((noinline)) int16_t fir_axis(uint8_t a, uint8_t h)
{
    const fts_tap_t *tp = taps[a].tap;
    const int16_t *hb = hist_xy[a];
    uint8_t nt = taps[a].ntaps;
    if (nt == 2 && tp[0].delay == tp[1].delay) {
        // a plain delay (two taps at the same place always weigh 256 together): X and Y
        // without a shaper
        return hb[(uint8_t)(h - tp->delay) & (FTS_HIST - 1)];
    }
    // value = 256 * vh + vl, with vl unsigned. The weights sum to 256, so both sums fit into
    // 16 bit, and 8 x 8 bit multiplies are what the AVR has in hardware.
    uint16_t lo = fir_rem[a];  // sum of vl * w, at most 255 * 256 + 255
    int16_t  hi = 0;           // sum of vh * w, at most 128 * 256 either way
#ifdef __AVR__
    // the same loop written out (27 cycles a tap, gcc's takes 34)
    {
        const fts_tap_t *t = tp;
        uint8_t ix, vl, vh, w;
        const int16_t *x;
        __asm__ volatile(
            "1:\n\t"
            "ld    %[ix], Z+\n\t"          // delay
            "neg   %[ix]\n\t"
            "add   %[ix], %[h]\n\t"        // h - delay
            "andi  %[ix], %[mask]\n\t"
            "lsl   %[ix]\n\t"
            "movw  %A[x], %A[hb]\n\t"
            "add   %A[x], %[ix]\n\t"
            "adc   %B[x], __zero_reg__\n\t"
            "ld    %[vl], X+\n\t"
            "ld    %[vh], X\n\t"
            "ld    %[w], Z+\n\t"           // weight
            "mul   %[vl], %[w]\n\t"
            "add   %A[lo], r0\n\t"
            "adc   %B[lo], r1\n\t"
            "mulsu %[vh], %[w]\n\t"
            "add   %A[hi], r0\n\t"
            "adc   %B[hi], r1\n\t"
            "clr   __zero_reg__\n\t"
            "dec   %[nt]\n\t"
            "brne  1b"
            : [t] "+z"(t), [x] "=&x"(x), [ix] "=&d"(ix), [vl] "=&r"(vl), [vh] "=&a"(vh), [w] "=&a"(w),
              [lo] "+r"(lo), [hi] "+r"(hi), [nt] "+r"(nt)
            : [hb] "r"(hb), [h] "r"(h), [mask] "M"(FTS_HIST - 1)
            : "memory");
    }
#else
    do {
        const int16_t v = hb[(uint8_t)(h - tp->delay) & (FTS_HIST - 1)];
        const uint8_t w = tp->weight;
        lo += (uint16_t)(uint8_t)v * (uint16_t)w;
        hi += fts_mulsu((int8_t)(v >> 8), w);
        ++tp;
    } while (--nt);
#endif
    // The sum is in 1/65536 step. Hand on whole 1/256 steps and keep the rest for the next
    // tick: nothing is lost, the step count stays exact.
    fir_rem[a] = (uint8_t)lo;
    return hi + (int16_t)(lo >> 8);
}

// Z or E (i = 0, 1): the same with exactly two taps, a delay split between two ticks.
static __attribute__((noinline)) int16_t fir_ze(uint8_t i, uint8_t h)
{
    const fts_tap_t *tp = taps_ze[i];
    const int16_t *hb = i ? hist_e : hist_z;
    const uint8_t mask = i ? FTS_HIST - 1 : FTS_HIST_ZE - 1;
    const int16_t v0 = hb[(uint8_t)(h - tp[0].delay) & mask];
    if (tp[0].delay == tp[1].delay) return v0;
    const int16_t v1 = hb[(uint8_t)(h - tp[1].delay) & mask];
    const uint8_t w0 = tp[0].weight, w1 = tp[1].weight;
    uint16_t lo = fir_rem[FTS_Z + i];
    lo += (uint16_t)(uint8_t)v0 * (uint16_t)w0;
    lo += (uint16_t)(uint8_t)v1 * (uint16_t)w1;
    const int16_t hi = (int16_t)(int8_t)(v0 >> 8) * (int16_t)w0 + (int16_t)(int8_t)(v1 >> 8) * (int16_t)w1;
    fir_rem[FTS_Z + i] = (uint8_t)lo;
    return hi + (int16_t)(lo >> 8);
}

#ifdef FTS_HARMONICS
static int8_t hc_target(uint8_t a, uint16_t m);
#endif
#ifdef FTS_FINE
static uint16_t fine_mul[2];
static uint8_t fine_iv[2];

// 125 * 4096 / m for m = 2048..4095 in steps of 8 (the middle of each step), rounded
static const uint8_t fine_inv[256] PROGMEM = {250,249,248,247,246,245,244,243,242,241,240,239,238,237,237,236,235,234,233,232,231,231,230,229,228,227,227,226,225,224,223,223,222,221,220,220,219,218,217,217,216,215,214,214,213,212,212,211,210,209,209,208,207,207,206,205,205,204,203,203,202,202,201,200,200,199,198,198,197,197,196,195,195,194,194,193,192,192,191,191,190,190,189,189,188,187,187,186,186,185,185,184,184,183,183,182,182,181,181,180,180,179,179,178,178,177,177,176,176,175,175,174,174,173,173,172,172,171,171,170,170,170,169,169,168,168,167,167,166,166,166,165,165,164,164,163,163,163,162,162,161,161,161,160,160,159,159,159,158,158,157,157,157,156,156,156,155,155,154,154,154,153,153,153,152,152,151,151,151,150,150,150,149,149,149,148,148,148,147,147,147,146,146,146,145,145,145,144,144,144,143,143,143,142,142,142,141,141,141,141,140,140,140,139,139,139,138,138,138,137,137,137,137,136,136,136,135,135,135,135,134,134,134,133,133,133,133,132,132,132,132,131,131,131,130,130,130,130,129,129,129,129,128,128,128,128,127,127,127,127,126,126,126,126,125,125};

void fts_fine_scale(uint16_t m, uint16_t *mul, uint8_t *inv)
{
    uint16_t p = 16;
    if (!m) { *mul = 0; *inv = 0; return; }
    if (m >= 4096) {
        // fast axis (more than one step per slot is possible): only the first step is timed
        *mul = 16;
        *inv = (uint8_t)((uint16_t)(64000u / (m >> 3))); // 125 * 4096 / m, at most 125
        return;
    }
    while (m < 2048) { m <<= 1; p <<= 1; }
    *mul = p;
    *inv = pgm_read_byte(&fine_inv[(m >> 3) - 256]);
}
#endif

// ------------------------------------------------------------------------------------------
// Pressure advance. The offset of E is K times its speed. Klipper's and Prusa Buddy's way: the
// speed is averaged around the delay c of E, so a sudden change of speed (a junction) does not ask
// for an infinite E step rate. The average is weighted with a triangle (Bartlett window, as in
// Buddy, M572 W = its full width): weight h - |d - c| at delay d, over delays c-h+1 .. c+h-1,
// weights summing to h^2. With v the E per tick (1/256 step) of ticks whose E comes only from
// blocks with pressure advance (0 for the others):
//   S = sum of (h - |d - c|) v(d),   target offset T = K[ticks] * S / h^2,
//   handed on: T - (what was handed on so far)
// S is kept running with two box sums, A over delays c-h+1 .. c and B over c+1 .. c+h: when the
// line moves on a tick, every sample in A gains one weight and every one in B loses one, so
// S += A - B after A and B have taken their entering and leaving samples. All three are exact
// integers and are 0 once the window holds no advanced E, so T is 0 and the advance has returned
// all its steps: the net E step count is not changed, whatever K was on the way.
// ------------------------------------------------------------------------------------------
static uint8_t  pa_flag[FTS_HIST / 8];      // bit per tick in the delay line: E of that tick is advanced
static const uint8_t pa_bit[8] PROGMEM = {1, 2, 4, 8, 16, 32, 64, 128};
static uint8_t  pa_c, pa_half = 1;          // centre delay c and half width h of the triangle
static uint8_t  pa_half_req = FTS_PA_HALF;  // h asked for (M572 W)
static uint8_t  pa_half_pend;               // pa_half_req is new: taken over once the window is empty
static uint16_t pa_k;                       // K in 1/10000 s
static uint32_t pa_k_win;                   // K[ticks] / h^2 in 1/256
static uint32_t pa_sum_a, pa_sum_b;         // A and B, 1/256 step
static uint32_t pa_win_sum;                 // S, 1/256 step
static int32_t  pa_given;                   // advance handed on so far, 1/256 step
static uint8_t  pa_live;                    // ticks until no advanced E is left in delays 0 .. c+h+1

// K is in 1/10000 s and a tick is 1 ms, so K[ticks] = pa_k / 10.
static void pa_scale(void)
{
    const uint16_t l10 = (uint16_t)pa_half * pa_half * 10u;
    pa_k_win = ((uint32_t)pa_k * 256u + l10 / 2) / l10;
}

void fts_set_pa(uint16_t k)
{
    if (k > 10000) k = 10000;
    pa_k = k;
    pa_scale();
}

// Triangle centred on the delay c of E, as wide as asked and as the delay line allows (the
// running sums read delays c-h+1 .. c+h+1). Only while no advanced E is in the window.
static void pa_window(uint8_t c)
{
    uint8_t h = pa_half_req;
    if (h > c + 1) h = c + 1;
    if ((uint16_t)(c + h + 1) > FTS_HIST - 1u) h = (uint8_t)(FTS_HIST - 2u - c);
    if (!h) h = 1; // h = 1: the plain speed, not averaged
    pa_c = c; pa_half = h;
    pa_scale();
}

void fts_set_pa_half(uint8_t h)
{
    if (h > FTS_PA_HALF) h = FTS_PA_HALF;
    pa_half_req = h;
    pa_half_pend = 1;
}

// E of the tick at delay line index i, if it is advanced
static inline uint16_t pa_e_at(uint8_t i)
{
    i &= FTS_HIST - 1;
    if (!(pa_flag[i >> 3] & (uint8_t)pgm_read_byte(&pa_bit[i & 7]))) return 0;
    const int16_t v = hist_e[i];
    return v > 0 ? (uint16_t)v : 0;
}

int32_t fts_pa_steps(void)
{
    return (pa_given + 128) >> 8;
}

// Once per tick, after hist_e[h] and its flag are in: the advance for this tick.
static int16_t pa_step(uint8_t h)
{
    const uint16_t mid = pa_e_at(h - pa_c - 1);
    pa_sum_a += pa_e_at(h - pa_c + pa_half - 1);
    pa_sum_a -= mid;
    pa_sum_b += mid;
    pa_sum_b -= pa_e_at(h - pa_c - pa_half - 1);
    pa_win_sum += pa_sum_a;
    pa_win_sum -= pa_sum_b;
    int32_t t = 0;
    if (pa_win_sum && pa_k_win) {
        // pa_win_sum * pa_k_win / 256 in two parts, so that nothing overflows (S <= h^2 * 25600
        // and pa_k_win <= 2560000 / h^2, so S * pa_k_win < 2^36: the high part times
        // pa_k_win >> 8 stays below 2^31)
        t = (int32_t)(pa_win_sum * (uint16_t)(pa_k_win >> 8)) + (int32_t)((pa_win_sum * (uint8_t)pa_k_win) >> 8);
    }
    int32_t d = t - pa_given;
    if (d > (int32_t)FTS_PA_MAX) d = FTS_PA_MAX;
    else if (d < -(int32_t)FTS_PA_MAX) d = -(int32_t)FTS_PA_MAX;
    pa_given += d;
    return (int16_t)d;
}

// One axis of fts_produce(): the delay line, the shaper (pressure advance for E), the magnitude,
// direction and gain of the time slice. Inlined with a constant axis.
static inline __attribute__((always_inline)) void prod_axis(const uint8_t a, const uint8_t h, fts_seg_t *s, uint8_t *dir)
{
    const int16_t d = gen_d[a];
    int16_t m;
    if (a < 2) {
        hist_xy[a][h] = d;
#ifdef FTS_EXCITE
        if (d) quiet[a] = 0; else if (quiet[a] != 255) ++quiet[a];
#endif
#ifdef FTS_HOMING
        m = z_direct > 1 ? d : fir_axis(a, h);
    }
    else if (a == FTS_Z) { hist_z[h & (FTS_HIST_ZE - 1)] = d; m = z_direct ? d : fir_ze(0, h); }
    else if (z_direct > 1) { hist_e[h] = d; m = d; }
#else
        m = fir_axis(a, h);
    }
    else if (a == FTS_Z) { hist_z[h & (FTS_HIST_ZE - 1)] = d; m = fir_ze(0, h); }
#endif
    else {
        hist_e[h] = d; m = fir_ze(1, h);
        if (pa_live || pa_given) m += pa_step(h);
    }
    if (m < 0) { *dir |= (uint8_t)(1 << a); m = -m; }
    s->mag[a] = (uint16_t)m;
#ifdef FTS_HARMONICS
    if (a < FTS_HC_AXES) s->hc[a] = hc_target(a, (uint16_t)m);
#endif
#ifdef FTS_FINE
    if (a < 2) {
        // the same speed as last time (cruise) needs no new scale
        static uint16_t last[2];
        if ((uint16_t)m != last[a]) {
            last[a] = (uint16_t)m;
            fts_fine_scale((uint16_t)m, &fine_mul[a], &fine_iv[a]);
        }
        s->fmul[a] = fine_mul[a];
        s->finv[a] = fine_iv[a];
    }
#endif
}

#ifdef FTS_EXCITE
// ------------------------------------------------------------------------------------------
// Resonance test excitation, see fts_excite()
// ------------------------------------------------------------------------------------------
// sin(i * pi / 128) * 32767, i = 0..64 (a quarter wave)
static const int16_t exc_sin[65] PROGMEM = {
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512, 10278, 11039,
    11793, 12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159,
    20787, 21403, 22005, 22594, 23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245,
    27683, 28105, 28510, 28898, 29268, 29621, 29956, 30273, 30571, 30852, 31113, 31356, 31580,
    31785, 31971, 32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757, 32767};
static volatile uint8_t exc_on;
static uint8_t  exc_axis;
static uint16_t exc_phase, exc_dphase;
static uint16_t exc_amp, exc_target, exc_rate; // 1/256 step; exc_rate: change per tick
static int32_t  exc_pos;                       // offset handed on so far, 1/256 step

int16_t fts_sine(uint16_t ph)
{
    uint8_t i = (uint8_t)(ph >> 8);      // 256 per cycle
    const uint8_t q = i >> 6;
    i &= 63;
    if (q & 1) i = 64 - i;
    const int16_t v = (int16_t)pgm_read_word(&exc_sin[i]);
    return (q & 2) ? -v : v;
}

void fts_excite(uint8_t axis, uint16_t dphase, uint16_t amp)
{
    if (amp > 0x7FFF) amp = 0x7FFF;
    if (!exc_on) {
        if (!amp) return;
        exc_axis = axis; exc_phase = 0; exc_amp = 0; exc_pos = 0;
    }
    exc_dphase = dphase;
    exc_target = amp;
    const uint16_t d = (exc_amp > amp ? exc_amp - amp : amp - exc_amp) >> 6; // FTS_EXC_RAMP
    exc_rate = d ? d : 1;
    exc_on = 1;
}

uint8_t fts_exciting(void) { return exc_on; }

static void exc_tick(void)
{
    if (exc_amp < exc_target) { exc_amp = (exc_target - exc_amp > exc_rate) ? exc_amp + exc_rate : exc_target; }
    else if (exc_amp > exc_target) { exc_amp = (exc_amp - exc_target > exc_rate) ? exc_amp - exc_rate : exc_target; }
    exc_phase += exc_dphase;
    const int32_t p = exc_amp ? (int32_t)(((int32_t)exc_amp * fts_sine(exc_phase)) >> 15) : 0;
    const int16_t v = (int16_t)(p - exc_pos);
    exc_pos = p;
    gen_d[exc_axis] += v;
    if (!exc_amp && !p) exc_on = 0; // back where it started
}
#endif

#ifdef FTS_HOMING
static __attribute__((noinline)) void tap_len_set(void)
{
    uint8_t m = 0;
    for (uint8_t a = 0; a < 2; ++a) {
        for (uint8_t i = 0; i < taps[a].ntaps; ++i) if (taps[a].tap[i].delay > m) m = taps[a].tap[i].delay;
        for (uint8_t i = 0; i < 2; ++i) if (taps_ze[a][i].delay > m) m = taps_ze[a][i].delay;
    }
    tap_len = m + 1;
}
#endif

#ifdef FTS_EXCITE
// A pending change (fts_set_taps_live), once per tick before the motion is entered
static __attribute__((noinline)) void swap_poll(void)
{
    uint8_t any = 0;
    for (uint8_t a = 0; a < 2; ++a) {
        if (!swap_pend[a]) continue;
        if (quiet[a] >= swap_end[a]) { // nothing either tap set reads: a plain swap
            taps[a] = taps_new[a];
            swap_pend[a] = 0;
#ifdef FTS_HOMING
            tap_len_set();
#endif
        } else any = 1;
    }
    swap_any = any;
}
#endif

uint8_t fts_produce(void)
{
    uint8_t head = seg_head;
    uint8_t next = (head + 1) & (FTS_SEG_Q - 1);
    if (next == seg_tail) return 0;
    // completely idle: nothing in the delay lines and no block waiting -> produce nothing
#ifdef FTS_EXCITE
    if (!gen.block && !hist_busy && !exc_on && (gen_frozen || !gen_load_block())) return 0;
#else
    if (!gen.block && !hist_busy && (gen_frozen || !gen_load_block())) return 0;
#endif

#ifdef FTS_EXCITE
    if (swap_any) {
#ifdef FTS_HOMING
        if (!hist_busy) {
            // From rest: every tap has read all there was. What still lies further back in the lines
            // (they do not run on to their end, tap_len) must not come out through a longer tap.
            memset(hist_xy, 0, sizeof(hist_xy));
            quiet[0] = quiet[1] = 255;
        }
#endif
        swap_poll();
    }
#endif
    gen_d[0] = gen_d[1] = gen_d[2] = gen_d[3] = 0;
    pa_tick = 1;
    if (!gen_frozen) gen_tick();
#ifdef FTS_EXCITE
    if (exc_on) exc_tick();
#endif

    uint8_t h = (hist_head + 1) & (FTS_HIST - 1);
    hist_head = h;
    // With K = 0 nothing is marked, so the window stays empty and the advance costs nothing.
    const uint8_t hbit = (uint8_t)pgm_read_byte(&pa_bit[h & 7]); // (1 << (h & 7) is a loop on the AVR)
    if (pa_tick && pa_k && gen_d[FTS_E] > 0) {
        // a new triangle width (M572 W) once no advanced E is left in the window: the sums are 0
        if (pa_half_pend && !pa_live) {
            // Flags older than the old window may still be set (they are only cleared when their
            // index is written again); a wider window would take them out of B without them ever
            // having entered A. None is inside the window (pa_live is 0), so all can go.
            memset(pa_flag, 0, sizeof(pa_flag));
            pa_window(pa_c);
            pa_half_pend = 0;
        }
        pa_flag[h >> 3] |= hbit; pa_live = pa_c + pa_half + 2;
    }
    else { pa_flag[h >> 3] &= (uint8_t)~hbit; if (pa_live) --pa_live; }
    fts_seg_t *s = &segq[head];
    uint8_t dir = 0;
    // the four axes written out (a loop keeps its pointers on the stack)
    prod_axis(0, h, s, &dir);
    prod_axis(1, h, s, &dir);
    prod_axis(2, h, s, &dir);
    prod_axis(3, h, s, &dir);
    const uint8_t any = gen_d[0] || gen_d[1] || gen_d[2] || gen_d[3];
    s->dir = dir;
    // Motion entered now has left the delay lines after FTS_HIST ticks and the queue and the
    // DDA after FTS_SEG_Q more.
#ifdef FTS_HOMING
    // (the segment queue is looked at by fts_busy() itself. A line counts up to its longest tap; while a
    // change of the taps waits, in full, so that the pause it waits for is long enough.) Z alone has left its line after its delay,
    // which is none when it runs undelayed.
    if (any) {
#ifdef FTS_EXCITE
        const uint8_t line = swap_any ? FTS_HIST : tap_len;
#else
        const uint8_t line = tap_len;
#endif
        const uint8_t need = z_direct > 1 ? 1 : (gen_d[0] || gen_d[1] || gen_d[3]) ? line
            : z_direct ? 1 : (uint8_t)((taps_ze[0][0].delay > taps_ze[0][1].delay ? taps_ze[0][0].delay : taps_ze[0][1].delay) + 1);
        if (hist_busy <= need) hist_busy = need; else hist_busy = hist_busy - 1;
    } else if (hist_busy) hist_busy = hist_busy - 1;
    if (hist_busy < pa_live) hist_busy = pa_live; // the window of the pressure advance reaches further back
#else
    if (any) hist_busy = FTS_HIST + FTS_SEG_Q; else if (hist_busy) hist_busy = hist_busy - 1;
#endif
    // advance that a limited rate has held back still has to come out, and the last of it then
    // still has to get through the queue and the DDA (as motion entered now, see above)
    if (pa_given && hist_busy < FTS_SEG_Q + 2) hist_busy = FTS_SEG_Q + 2;
    seg_head = next;
    ++fts_ticks;
    return 1;
}

// ------------------------------------------------------------------------------------------
// Stage 4: fixed-rate DDA. The per-event fast path is fts_dda_event() in the header; this is
// the once-per-tick part.
// ------------------------------------------------------------------------------------------
BG_LEND fts_dda_t fts_dda;
#ifdef FTS_HARMONICS
#ifdef FTS_EVENT
// 32-byte aligned (no row crosses a 256-byte page): the step interrupts (fts_event_avr.h) address
// an entry of a row with an ori
BG_LEND int8_t  fts_hc_dd[FTS_HC_AXES][32] __attribute__((aligned(32)));
#else
BG_LEND int8_t  fts_hc_dd[FTS_HC_AXES][32];
#endif
uint8_t fts_hc_idx[FTS_HC_AXES];
BG_LEND static int8_t   hc_shift[FTS_HC_AXES][32];    // the shifts themselves (fts_hc_dd is their difference)
int8_t  fts_hc_gain[FTS_HC_AXES];             // share of the table in use: 0, 4, 8, 12, 16 (all of it)
BG_LEND static uint16_t hc_thresh[FTS_HC_AXES][4];    // speed from which 1, 2, 3, 4 quarters apply
static uint16_t hc_max[FTS_HC_AXES];          // speed from which nothing applies, 0 = no limit
#define HC_HYST 16                            // speed band in which the gain keeps its value
static uint8_t  hc_gated;                     // bit per axis: its gain depends on the speed
#ifdef FTS_EVENT
static uint8_t  hc_any;                       // bit per axis: the table is not all zero
#define HC_ANY(x) x
#else
#define HC_ANY(x)
#endif

// The axis stands on a whole step: half a step away from both boundaries of the cell of its
// present index. Boundary i is above index i, boundary i - 1 below it.
static void hc_rest_axis(uint8_t a)
{
    const uint8_t i = fts_hc_idx[a];
    const int8_t gain = fts_hc_gain[a];
    if (fts_dda.dir & (1 << a)) fts_dda.cnt[a] = FTS_HC_BIAS + 2048 + (int16_t)hc_shift[a][(i - 1) & 31] * gain;
    else                        fts_dda.cnt[a] = FTS_HC_BIAS + 2048 - (int16_t)hc_shift[a][i] * gain;
}

void fts_hc_rest(void)
{
    for (uint8_t a = 0; a < FTS_HC_AXES; ++a) hc_rest_axis(a);
}

// The motor made d steps that the plan does not know of (a babystep): the index follows it, and
// the sub-step phase is kept the same distance from the unshifted step grid, so that the cell
// boundaries are those of the new index. Interrupts off, outside the tick boundary.
void fts_hc_move_idx(uint8_t a, int8_t d)
{
    const uint8_t i = fts_hc_idx[a], k = (uint8_t)(i + d) & 31;
    const int8_t gain = fts_hc_gain[a];
    if (fts_dda.dir & (1 << a)) fts_dda.cnt[a] += (int16_t)(hc_shift[a][(k - 1) & 31] - hc_shift[a][(i - 1) & 31]) * gain;
    else                        fts_dda.cnt[a] += (int16_t)(hc_shift[a][i] - hc_shift[a][k]) * gain;
    fts_hc_idx[a] = k;
}

static int8_t hc_next_gain[FTS_HC_AXES]; // producer: share of the table for the last time slice

// Producer, once per time slice: the share of the table for speed m, one quarter away from
// the share of the slice before at most.
static int8_t hc_target(uint8_t a, uint16_t m)
{
    int8_t t = hc_next_gain[a];
    if (!(hc_gated & (uint8_t)(1 << a))) return t;
    const uint16_t max = hc_max[a];
    if (max && m >= max) { if (t) t -= 4; }
    else if (t < 16 && m >= hc_thresh[a][(uint8_t)t >> 2] && (!max || m + HC_HYST < max)) t += 4;
    else if (t && m + HC_HYST < hc_thresh[a][((uint8_t)t >> 2) - 1]) t -= 4;
    hc_next_gain[a] = t;
    return t;
}

// Tick boundary: take over a new gain. The boundaries of the present cell move with it; the
// sub-step phase is corrected so that the ideal position stays where it is.
static inline __attribute__((always_inline)) void hc_gain_apply(const uint8_t a, const int8_t t)
{
    if (t == fts_hc_gain[a]) return;
    const int8_t step = (int8_t)(t - fts_hc_gain[a]);
    const uint8_t i = fts_hc_idx[a];
    if (fts_dda.dir & (1 << a)) fts_dda.cnt[a] += (int16_t)hc_shift[a][(i - 1) & 31] * step;
    else                        fts_dda.cnt[a] -= (int16_t)hc_shift[a][i] * step;
    fts_hc_gain[a] = t;
}

// gain of an axis that stands still
static void hc_gain_rest(uint8_t a)
{
    int8_t gain = 0;
    while (gain < 16 && !hc_thresh[a][(uint8_t)gain >> 2]) gain += 4;
    fts_hc_gain[a] = hc_next_gain[a] = gain;
}

void fts_hc_gate(uint8_t a, uint16_t from, uint16_t full, uint16_t max)
{
    if (full < from) full = from;
    for (uint8_t k = 0; k < 4; ++k)
        hc_thresh[a][k] = from + (uint16_t)(((uint32_t)(full - from) * k) / 3);
    hc_max[a] = max;
    if (full || max) hc_gated |= (uint8_t)(1 << a); else hc_gated &= (uint8_t)~(1 << a);
    hc_gain_rest(a);
    hc_rest_axis(a);
}

void fts_hc_set(uint8_t a, const int8_t *d)
{
    HC_ANY(hc_any &= (uint8_t)~(1 << a);)
    for (uint8_t j = 0; j < 32; ++j) {
        hc_shift[a][j] = d[j];
        fts_hc_dd[a][j] = (int8_t)(d[j] - d[(j + 1) & 31]);
        HC_ANY(if (d[j]) hc_any |= (uint8_t)(1 << a);)
    }
    fts_hc_idx[a] = 0;
    hc_gain_rest(a);
    hc_rest_axis(a);
}
#endif //FTS_HARMONICS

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
                // mirror the sub-step phase: exact reversal
#ifdef FTS_HARMONICS
                if (a < FTS_HC_AXES)
                    fts_dda.cnt[a] = (4095 + 2 * FTS_HC_BIAS) - fts_dda.cnt[a]
                                     + FTS_HC_STEP(a, (fts_hc_idx[a] - 1) & 31);
                else
#endif
                    fts_dda.cnt[a] = 4095 - fts_dda.cnt[a];
                fts_hook_set_dir(a, ndir & bit);
            }
        }
    }
#ifdef FTS_FINE
    fts_dda.fmul[0] = s->fmul[0]; fts_dda.fmul[1] = s->fmul[1];
    fts_dda.finv[0] = s->finv[0]; fts_dda.finv[1] = s->finv[1];
#endif
#ifdef FTS_HARMONICS
    {
        // one axis per tick: at most one multiplication here. Written out per axis, so the
        // compiler addresses the tables directly.
        if (tail & 1) hc_gain_apply(1, s->hc[1]); else hc_gain_apply(0, s->hc[0]);
    }
#endif
    seg_tail = (tail + 1) & (FTS_SEG_Q - 1);
    if (!act) return 1;
    fts_dda.sub = FTS_SUB;
    return 0;
}

#ifdef FTS_EVENT
#ifdef __AVR__
typedef __uint24 ev_u24;            // shifts of a 24 bit value: 3 bytes, not 4
#else
typedef uint32_t ev_u24;
#endif
#ifdef __AVR__
typedef __int24 ev_i24;
#else
typedef int32_t ev_i24;
#endif
// 2^31 / (32768 + 128 i), i = 0..256 (the first one clamped to 65535)
static const uint16_t ev_rec[257] PROGMEM = {
    65535, 65281, 65028, 64777, 64528, 64281, 64035, 63792, 63550, 63310, 63072, 62836,
    62602, 62369, 62138, 61909, 61681, 61455, 61231, 61008, 60787, 60568, 60350, 60133,
    59919, 59705, 59494, 59283, 59075, 58867, 58662, 58457, 58254, 58053, 57852, 57654,
    57456, 57260, 57065, 56872, 56680, 56489, 56299, 56111, 55924, 55738, 55554, 55370,
    55188, 55007, 54828, 54649, 54471, 54295, 54120, 53946, 53773, 53601, 53431, 53261,
    53092, 52925, 52759, 52593, 52429, 52265, 52103, 51942, 51782, 51622, 51464, 51306,
    51150, 50995, 50840, 50686, 50534, 50382, 50231, 50081, 49932, 49784, 49637, 49490,
    49345, 49200, 49056, 48913, 48771, 48630, 48489, 48349, 48210, 48072, 47935, 47798,
    47663, 47528, 47393, 47260, 47127, 46995, 46864, 46733, 46603, 46474, 46346, 46218,
    46091, 45965, 45839, 45714, 45590, 45467, 45344, 45222, 45100, 44979, 44859, 44739,
    44620, 44502, 44384, 44267, 44151, 44035, 43919, 43805, 43691, 43577, 43464, 43352,
    43240, 43129, 43019, 42908, 42799, 42690, 42582, 42474, 42367, 42260, 42154, 42048,
    41943, 41838, 41734, 41631, 41528, 41425, 41323, 41222, 41121, 41020, 40920, 40820,
    40721, 40623, 40525, 40427, 40330, 40233, 40137, 40041, 39946, 39851, 39756, 39662,
    39569, 39476, 39383, 39291, 39199, 39108, 39017, 38926, 38836, 38746, 38657, 38568,
    38480, 38392, 38304, 38217, 38130, 38044, 37958, 37872, 37787, 37702, 37617, 37533,
    37449, 37366, 37283, 37200, 37118, 37036, 36954, 36873, 36792, 36712, 36631, 36552,
    36472, 36393, 36314, 36236, 36158, 36080, 36003, 35926, 35849, 35772, 35696, 35620,
    35545, 35470, 35395, 35320, 35246, 35172, 35099, 35026, 34953, 34880, 34808, 34735,
    34664, 34592, 34521, 34450, 34380, 34309, 34239, 34169, 34100, 34031, 33962, 33893,
    33825, 33757, 33689, 33622, 33554, 33487, 33421, 33354, 33288, 33222, 33157, 33091,
    33026, 32961, 32897, 32832, 32768,
};

// 125 * 2^s and 125 * 2^(s - 3), s = 3..9
static const uint16_t ev_k125[7][2] PROGMEM = {
    {1000, 125}, {2000, 250}, {4000, 500}, {8000, 1000}, {16000, 2000}, {32000, 4000}, {64000, 8000}};

// r with 1/m = r * 2^s / 2^31 for m shifted left s places (top bit set), r 16 bits: table and
// linear interpolation, relative error about 2e-6. No division.
static inline __attribute__((always_inline)) uint16_t ev_recip_norm(uint16_t m)
{
    // (m >> 7 through fts_shl1: gcc 15.3 makes "lsl lo; mov; rol" of a 16 bit shift right by 7
    // into another register and shifts m's own low byte with it, which f below still needs)
    const uint8_t i = (uint8_t)(fts_shl1(m) >> 8); // 256..511 -> 0..255 after the top bit
    const uint8_t f = (uint8_t)m & 0x7F;
    const uint16_t a = pgm_read_word(&ev_rec[i]);
    const uint16_t b = pgm_read_word(&ev_rec[i + 1]);
    // neighbours differ by less than 256: one 8 x 8 bit multiplication
    return a - (uint16_t)((uint16_t)((uint8_t)(a - b) * f) >> 7);
}

// The steps of one tick of an axis with magnitude m (not 0) and DDA phase c: the time of the
// first one and their spacing, in 1/256 timer count.
//   dt = 2^17 * 1000 / m = 1000 r 2^s / 2^14,  t1 = (4096 - c) * 125 * 256 / m
// Step k is at (4096 k - c) / m DDA periods = (4096 k - c) * 125 * 256 / m.
// The general form, used below 64 / 256 steps per tick only: there a tick has one step at
// most, so no speed is asked of it.
static __attribute__((noinline)) void ev_times_slow(uint16_t m, uint16_t c, uint32_t *t1, uint32_t *dt)
{
    uint8_t sh = 0;
    while (!(m & 0x8000)) { m <<= 1; ++sh; }
    const uint16_t r = ev_recip_norm(m);
    const uint32_t d1000 = (uint32_t)r * 1000u;
    const uint32_t x = (((uint32_t)(uint16_t)(4096 - c) * r) >> 7) * 125u;
    if (sh >= 14) *dt = d1000 << (sh - 14); else *dt = d1000 >> (14 - sh);
    *t1 = x >> (16 - sh);
}

// The same for m >= 8192 (32 steps per tick and more: only E is that fast), s = 0..2
static __attribute__((noinline)) void ev_times_wide(uint16_t m, uint16_t c, uint32_t *t1, uint32_t *dt)
{
    uint16_t k = 125;
    while (!(m & 0x8000)) { m <<= 1; k <<= 1; }
    const uint16_t r = ev_recip_norm(m);
    // dt = r * 1000 >> (14 - s) = r k >> 11
    *dt = (ev_u24)(((uint32_t)r * k) >> 8) >> 3;
    // t1 = ((y >> 7) * 125) >> (16 - s) = z k >> 16 with z = y >> 7 (22 bits), in two parts
    const uint32_t y2 = ((uint32_t)(uint16_t)(4096 - c) * r) << 1;
    const uint16_t zl = (uint16_t)(y2 >> 8);
    const uint8_t zh = (uint8_t)(y2 >> 24);
    const uint16_t lo = (uint16_t)(((uint32_t)zl * k) >> 16);
    const uint16_t h0 = (uint16_t)(zh * (uint8_t)k), h1 = (uint16_t)(zh * (uint8_t)(k >> 8));
    *t1 = (uint32_t)lo + h0 + ((uint32_t)h1 << 8);
}

// The same values, written for an 8 bit CPU: the shift s goes into the factor k = 125 * 2^s
// (which fits 16 bits from m = 64 on), so there is no shift by a variable count, and every
// multiplication is 16 x 16 or 8 x 8 bits.
static inline __attribute__((always_inline)) void ev_times_body(uint16_t m, uint16_t c, uint32_t *t1, uint32_t *dt)
{
    if (m < 64) { ev_times_slow(m, c, t1, dt); return; }
    if (m >= 8192) { ev_times_wide(m, c, t1, dt); return; }
    // normalise: s = 3..9 places, in at most three steps (no loop: gcc makes a library call of it)
    // (s counts from 0 here, 3 below the s of the comment above)
    uint8_t s = 0;
    if (!(m & 0x1E00)) { m <<= 7; s = 4; } // (gcc: a byte move and a shift right)
    else m = fts_shl1(fts_shl1(fts_shl1(m)));
    if (!(m & 0xC000)) { m = fts_shl1(fts_shl1(m)); s += 2; }
    if (!(m & 0x8000)) { m = fts_shl1(m); s += 1; }
    const uint16_t k = pgm_read_word(&ev_k125[s][0]);
    const uint16_t k8 = pgm_read_word(&ev_k125[s][1]);
    const uint16_t r = ev_recip_norm(m);
    // dt = r * 1000 >> (14 - s) = r k >> 11 = r (k / 8) >> 8 (k / 8 is whole from s = 3 on)
    *dt = (ev_u24)(fts_mul16(r, k8) >> 8);
    // t1 = ((y >> 7) * 125) >> (16 - s) = z k >> 16 with z = y >> 7 (22 bits), in two parts
    const uint32_t y2 = fts_mul16((uint16_t)(4096 - c), r) << 1;
    const uint16_t zl = (uint16_t)(y2 >> 8);
    const uint8_t zh = (uint8_t)(y2 >> 24);
    const uint16_t lo = (uint16_t)(fts_mul16(zl, k) >> 16);
    *t1 = (uint32_t)lo + fts_mul8x16(zh, k);
}
// Called: everywhere but in the hot spots (E, and X / Y with the harmonic compensation), which
// have the body inline (about 90 cycles less a call: no register saves, no stores through pointers)
static __attribute__((noinline)) void ev_times(uint16_t m, uint16_t c, uint32_t *t1, uint32_t *dt)
{
    ev_times_body(m, c, t1, dt);
}
// The hot spots: the body inline (about 1.2 KB of flash), or the call where flash is short
// (build option FTS_EV_INLINE off, e.g. with the MMU code in).
#ifdef FTS_EV_INLINE
#define ev_times_hot ev_times_body
#else
#define ev_times_hot ev_times
#endif

// An axis without the harmonic compensation, one tick at magnitude m from phase c (< 4096): the
// new phase into fts_dda.cnt[a], the step times into o; returns the number of steps.
static inline __attribute__((always_inline)) uint8_t ev_plain_axis(uint8_t a, uint16_t m, uint16_t c, fts_ev_out_t *o)
{
    // c + 16 m: the steps (its multiples of 4096) and the new phase (the rest). In 16
    // bits, as m + c / 16 (m is below 2^15), and with shifts by 4 of bytes only (nibble
    // swaps on the AVR)
    const uint8_t cl = (uint8_t)c, ch = (uint8_t)(c >> 8);
    const uint16_t tot = m + (uint8_t)((uint8_t)(cl >> 4) | (uint8_t)(ch << 4));
    const uint8_t tl = (uint8_t)tot;
    fts_dda.cnt[a] = (uint16_t)((uint16_t)(uint8_t)(tl >> 4) << 8) | (uint8_t)((uint8_t)(tl << 4) | (cl & 15));
    const uint8_t n = (uint8_t)(tot >> 8);
    if (n) {
        if (a == 3) ev_times_hot(m, c, &o->t1[a], &o->dt[a]); // E: almost every tick of a print
        else ev_times(m, c, &o->t1[a], &o->dt[a]);
    }
    return n;
}

// Shifts by 4 written as nibble swaps of bytes: gcc -Os makes loops of them (5 cycles a place).
static inline __attribute__((always_inline)) uint16_t ev_shr4(uint16_t x)
{
    const uint8_t l = (uint8_t)x, h = (uint8_t)(x >> 8);
    return (uint16_t)((uint16_t)(uint8_t)(h >> 4) << 8) | (uint8_t)((uint8_t)(h << 4) | (uint8_t)(l >> 4));
}
static inline __attribute__((always_inline)) ev_u24 ev_shl4(uint16_t x)
{
    const uint8_t l = (uint8_t)x, h = (uint8_t)(x >> 8);
    return ((ev_u24)(uint8_t)(h >> 4) << 16) | ((ev_u24)(uint8_t)((uint8_t)(h << 4) | (uint8_t)(l >> 4)) << 8) | (uint8_t)(l << 4);
}

#ifdef FTS_HARMONICS
// how far back the first step of a tick may lie, in 1/256 count: 1000 counts (500 us)
#define EV_HC_T1_MIN (1000UL << 8)

// X or Y with the harmonic compensation, one tick: what the DDA (FTS_DDA_AXIS_HC) would do in
// its 16 periods, worked out at once. The phase c carries the bias. Before step k of the tick
// (k = 1, 2, ...) the phase is c + 16 m - 4096 (k - 1) + S(k - 1), S being the sum of the table
// steps made so far, which telescopes to a difference of two shifts: g (d[e] - d[e + k - 1])
// moving up (e = i), g (d[e - k + 1] - d[e]) moving down (e = i - 1). Step k is made when that
// reaches the top: R - 4096 (k - 1) >= s g d[e + s (k - 1)], with R = c + 16 m + s g d[e] - top
// and s = +1 / -1. |g d| <= 16 * 127 < 2048, so all steps but one are clear from R alone.
// Times: the phase grows by m per DDA period, so step k is at (top + 4096 (k - 1) - S(k - 1) - c)
// / m periods: the even spacing dt, less S dt / 4096. Returns the number of steps.
static inline __attribute__((always_inline)) uint8_t ev_hc_axis(uint8_t a, uint16_t m, fts_ev_out_t *o)
{
    const uint8_t down = fts_dda.dir & (uint8_t)(1 << a);
    const int8_t g = fts_hc_gain[a];
    const int8_t *d = hc_shift[a];
    const uint8_t i = fts_hc_idx[a];
    const uint8_t e = down ? (uint8_t)((i - 1) & 31) : i;
    const uint16_t c = fts_dda.cnt[a];
    int16_t ge = (int16_t)d[e] * g;
    if (down) ge = -ge;
    // R needs 20 bits (m < 2^15); everything after the first estimate of n fits 16 bits, so it
    // is worked out modulo 2^16 (no 32 bit shifts, which are loops on the AVR)
    const ev_i24 r = (ev_i24)c + (ev_i24)ev_shl4(m) + ge - FTS_HC_TOP;
    uint8_t n = 0;
    if (r >= 2032) n = (uint8_t)ev_shr4((uint16_t)((ev_u24)(r - 2032) >> 8)) + 1;
    // R - 4096 n: within -8672 .. 2031
    int16_t rn = (int16_t)((uint16_t)r - (uint16_t)((uint16_t)n << 12));
    int16_t gk = (int16_t)d[down ? (uint8_t)((e - n) & 31) : (uint8_t)((e + n) & 31)] * g;
    if (down) gk = -gk;
    if (rn >= gk) {
        ++n;
        rn -= 4096;
        gk = (int16_t)d[down ? (uint8_t)((e - n) & 31) : (uint8_t)((e + n) & 31)] * g;
        if (down) gk = -gk;
    }
    fts_dda.cnt[a] = (uint16_t)(rn + FTS_HC_TOP - gk);
    fts_hc_idx[a] = down ? (uint8_t)((i - n) & 31) : (uint8_t)((i + n) & 31);
    o->q[a] = 0;
    if (!n) return 0;
    // c may lie above the top (after a reversal or a change of the gain): then the first step
    // is due before the tick starts (t1 negative, modulo 2^32); the step interrupt makes it at
    // once, and the others keep their times. At a small m that time lies far back (up to
    // 4096 / m periods), past what the 24 bit time and the 16 bit compare in the step interrupt
    // can hold: it is limited to EV_HC_T1_MIN (only its order matters for a step already due).
    const int16_t c0 = (int16_t)c - FTS_HC_BIAS;
    if (a < 2) ev_times_hot(m, (uint16_t)c0, &o->t1[a], &o->dt[a]);
    else ev_times(m, (uint16_t)c0, &o->t1[a], &o->dt[a]);
    if (c0 > 4096) {
        uint32_t x;
        ev_times(m, (uint16_t)(8192 - c0), &o->t1[a], &x);
        if (o->t1[a] > EV_HC_T1_MIN) o->t1[a] = EV_HC_T1_MIN;
        o->t1[a] = (uint32_t)-(int32_t)o->t1[a];
    }
    if (n < 2 || !g || !(hc_any & (uint8_t)(1 << a))) return n;
    const uint8_t j = down ? (uint8_t)((i - 2) & 31) : i;
    if (n == 2) {
        // one spacing: exactly, (4096 - S(1)) / m periods (dt may not even fit 24 bits here)
        uint32_t x;
        ev_times(m, (uint16_t)((int16_t)fts_hc_dd[a][j] * g), &o->dt[a], &x);
        return n;
    }
    // the step interrupt: dd * q with q = g dt / 4096 (n >= 3 needs m >= 258: dt < 2^19)
    // (g dt < 2^23: 24 bits; the shifts by 12 and 5 as byte moves and 16 bit shifts)
    // (g dt modulo 2^24 as 8 x 16 and 8 x 8 bits: gcc calls a 24 x 24 bit multiplication)
    const uint32_t dta = o->dt[a];
    const ev_u24 gdt = (ev_u24)fts_mul8x16((uint8_t)g, (uint16_t)dta)
                       + ((ev_u24)(uint8_t)((uint8_t)g * (uint8_t)(dta >> 16)) << 16);
    const uint16_t q = ev_shr4((uint16_t)((ev_u24)(gdt + 2048) >> 8));
    o->q[a] = q;
    o->j[a] = j;
    o->dt[a] += (uint16_t)(q << 5);
    return n;
}
#endif

// One axis of fts_event_boundary(). Inlined with a constant axis, so that every array is
// addressed directly (a loop over the axes keeps its pointers on the stack).
static inline __attribute__((always_inline)) void ev_bnd_axis(const uint8_t a, const fts_seg_t *s, uint8_t ndir, uint8_t tail, fts_ev_out_t *o)
{
    const uint8_t bit = (uint8_t)(1 << a);
    const uint16_t m = s->mag[a];
    o->n[a] = 0;
#ifdef FTS_HARMONICS
    if (a < FTS_HC_AXES) {
        // as fts_tick_boundary: the mirror with the present gain, then the gain of this tick
        // for one of the two axes
        if (m && ((ndir ^ fts_dda.dir) & bit)) {
            fts_dda.dir ^= bit;
            fts_dda.cnt[a] = (4095 + 2 * FTS_HC_BIAS) - fts_dda.cnt[a] + FTS_HC_STEP(a, (fts_hc_idx[a] - 1) & 31);
        }
#if FTS_HC_AXES == 2
        if ((tail & 1) == a) hc_gain_apply(a, s->hc[a]);
#else
        if ((tail & 3) == a) hc_gain_apply(a, s->hc[a]);
#endif
        if (!m) return;
        uint8_t n;
        const uint16_t c0 = fts_dda.cnt[a] - FTS_HC_BIAS;
        if ((!fts_hc_gain[a] || !(hc_any & bit)) && c0 < 4096) {
            // no shift in use (gain 0: above the speed band, or an all-zero table) and the
            // phase inside its cell: what ev_hc_axis() would work out, the cheap way of the
            // other axes (exactly the same steps, times and phase)
            n = ev_plain_axis(a, m, c0, o);
            fts_dda.cnt[a] += FTS_HC_BIAS;
            o->q[a] = 0;
            fts_hc_idx[a] = (fts_dda.dir & bit) ? (uint8_t)((fts_hc_idx[a] - n) & 31) : (uint8_t)((fts_hc_idx[a] + n) & 31);
        } else n = ev_hc_axis(a, m, o);
        o->n[a] = n;
        if (fts_dda.dir & bit) fts_position[a] -= n; else fts_position[a] += n;
        return;
    }
#endif
    if (!m) return;
    if ((ndir ^ fts_dda.dir) & bit) {
        fts_dda.dir ^= bit;
        fts_dda.cnt[a] = 4095 - fts_dda.cnt[a]; // exact reversal, as in the DDA
    }
    const uint8_t n = ev_plain_axis(a, m, fts_dda.cnt[a], o);
    if (!n) return;
    o->n[a] = n;
    if (fts_dda.dir & bit) fts_position[a] -= n; else fts_position[a] += n;
}

uint8_t fts_event_boundary(fts_ev_out_t *o)
{
    const uint8_t tail = seg_tail;
    if (tail == seg_head) return 1;
    const fts_seg_t *s = &segq[tail];
    const uint8_t ndir = s->dir;
#if FTS_NUM_AXIS != 4
#error "fts_event_boundary handles four axes"
#endif
    ev_bnd_axis(0, s, ndir, tail, o);
    ev_bnd_axis(1, s, ndir, tail, o);
    ev_bnd_axis(2, s, ndir, tail, o);
    ev_bnd_axis(3, s, ndir, tail, o);
    o->dir = fts_dda.dir;
    seg_tail = (tail + 1) & (FTS_SEG_Q - 1);
    return 0;
}
#endif

// ------------------------------------------------------------------------------------------
uint8_t fts_busy(void)
{
#ifdef FTS_EXCITE
    if (exc_on) return 1;
#endif
#ifdef FTS_HOMING
    // hist_busy counts the delay lines only; what they gave out may still wait in the segment queue
    return gen_busy || hist_busy || seg_head != seg_tail;
#else
    return gen_busy || hist_busy;
#endif
}

#ifdef FTS_HOMING
uint8_t fts_z_is_direct(void) { return z_direct; }

void fts_z_direct(uint8_t on)
{
    if (z_direct == 2 || z_direct == on) return; // fts_direct_all() stays
    // what went out undelayed must not come out again
    if (z_direct) memset(hist_z, 0, sizeof(hist_z));
    if (z_direct > 1) {
        memset(hist_xy, 0, sizeof(hist_xy));
        memset(hist_e, 0, sizeof(hist_e));
        memset(fir_rem, 0, sizeof(fir_rem));
    }
    z_direct = on;
}

void fts_direct_all(void) { z_direct = 2; }
#endif

uint8_t fts_pipeline_busy(void)
{
#ifdef FTS_HOMING
    return hist_busy || seg_head != seg_tail;
#else
    return hist_busy;
#endif
}

uint8_t fts_ticks;

uint8_t fts_e_tick(void)
{
    // the tick being built is fts_ticks + 1; E's later tap is taps_ze[1][1]
    return (uint8_t)(fts_ticks + 1 + taps_ze[1][1].delay);
}

uint8_t fts_ticks_stepped(void)
{
    const uint8_t t = (uint8_t)(fts_ticks - ((seg_head - seg_tail) & (FTS_SEG_Q - 1)));
#ifdef FTS_EVENT
    return (uint8_t)(t - 2); // the tick being stepped and the one planned ahead of it
#else
    return fts_dda.sub ? (uint8_t)(t - 1) : t; // the DDA is in the middle of a tick
#endif
}

#ifdef FTS_EXCITE
uint8_t fts_set_taps_live(const fts_taps_t t[FTS_NUM_AXIS])
{
    // Z and E keep their delay: a new one would drop or repeat their samples
    for (uint8_t i = 0; i < 2; ++i)
        if (t[FTS_Z + i].ntaps != 2 || memcmp(t[FTS_Z + i].tap, taps_ze[i], sizeof(taps_ze[i]))) return 2;
    if (swap_any) return 0; // the last change still waits
    for (uint8_t a = 0; a < 2; ++a) {
        if (!memcmp(&t[a], &taps[a], sizeof(fts_taps_t))) continue;
        uint8_t end = 0;
        for (uint8_t i = 0; i < t[a].ntaps; ++i) if (t[a].tap[i].delay > end) end = t[a].tap[i].delay;
        for (uint8_t i = 0; i < taps[a].ntaps; ++i) if (taps[a].tap[i].delay > end) end = taps[a].tap[i].delay;
        FTS_ATOMIC {
            taps_new[a] = t[a];
            swap_end[a] = end;
            swap_pend[a] = 1;
            swap_any = 1;
        }
    }
    return 1;
}
#endif

uint8_t fts_set_taps(const fts_taps_t t[FTS_NUM_AXIS])
{
    if (fts_busy()) return 0;
    memcpy(taps, t, sizeof(taps));
#ifdef FTS_EXCITE
    swap_pend[0] = swap_pend[1] = 0; // the new taps are in
    swap_any = 0;
#endif
    // Z and E: fts_compute_taps() gives them two taps below FTS_HIST_ZE (a pulse split between
    // two ticks, or 2 x 128 at one tick). Anything else is taken as the delay without a shaper.
    for (uint8_t a = 0; a < 2; ++a) {
        const fts_taps_t *z = &t[FTS_Z + a];
        if (z->ntaps == 2 && z->tap[0].delay < FTS_HIST_ZE && z->tap[1].delay < FTS_HIST_ZE) {
            memcpy(taps_ze[a], z->tap, sizeof(taps_ze[a]));
        } else {
            taps_ze[a][0].delay = taps_ze[a][1].delay = FTS_PA_HALF;
            taps_ze[a][0].weight = taps_ze[a][1].weight = 128;
        }
    }
#ifdef FTS_HOMING
    tap_len_set();
    // The lines have not run on to their end: motion the old taps have read already may still lie where
    // a longer new one would read it again.
    memset(hist_xy, 0, sizeof(hist_xy));
    memset(hist_z, 0, sizeof(hist_z));
    memset(hist_e, 0, sizeof(hist_e));
#endif
    pa_window(taps_ze[1][0].delay);
    return 1;
}

void fts_flush(void)
{
#ifdef FTS_EXCITE
    exc_on = 0;
    // a pending change takes effect: with the delay lines cleared a plain swap is exact
    for (uint8_t a = 0; a < 2; ++a) if (swap_pend[a]) taps[a] = taps_new[a];
    swap_pend[0] = swap_pend[1] = 0;
    swap_any = 0;
    quiet[0] = quiet[1] = 255; // the delay lines are cleared below
#ifdef FTS_HOMING
    tap_len_set();
#endif
#endif
    FTS_ATOMIC {
        seg_tail = seg_head;
        memset(fts_dda.mag, 0, sizeof(fts_dda.mag));
        fts_dda.sub = 0;
        dda_fold_position();
        // The motor stands ahead by the pressure advance of the speed it was stopped at: no part of
        // where the print is in E (fts_pa_steps()), and it builds up anew after the stop.
        fts_position[FTS_E] -= fts_pa_steps();
    }
    memset(hist_xy, 0, sizeof(hist_xy));
    memset(hist_z, 0, sizeof(hist_z));
    memset(hist_e, 0, sizeof(hist_e));
    memset(fir_rem, 0, sizeof(fir_rem));
    memset(pa_flag, 0, sizeof(pa_flag));
    pa_win_sum = pa_sum_a = pa_sum_b = 0; pa_given = 0; pa_live = 0;
    hist_busy = 0;
    if (gen.block) { gen.block = 0; gen_busy = 0; fts_hook_block_done(); }
    FTS_ATOMIC { for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) fts_gen_position[a] = fts_position[a]; }
}

void fts_freeze(uint8_t on)
{
    gen_frozen = on;
}

#ifdef BGCODE
void fts_bg_lend(bg_lend_fn f)
{
    f(hist_xy, sizeof(hist_xy), BG_ZERO);
    f(hist_z, sizeof(hist_z), BG_ZERO);
    f(hist_e, sizeof(hist_e), BG_ZERO);
    f(segq, sizeof(segq), seg_head == seg_tail ? BG_IDLE : BG_SAVE);
    // state that stays while the printer stands still: saved
    f(&gen, sizeof(gen), BG_SAVE);
    f(&fts_dda, sizeof(fts_dda), BG_SAVE);
    f(taps, sizeof(taps), BG_SAVE);
#ifdef FTS_EXCITE
    f(taps_new, sizeof(taps_new), BG_SAVE);
#endif
#ifdef FTS_HARMONICS
    f(hc_shift, sizeof(hc_shift), BG_SAVE);
    f(hc_thresh, sizeof(hc_thresh), BG_SAVE);
    f(fts_hc_dd, sizeof(fts_hc_dd), BG_SAVE);
#endif
}
#endif

void fts_init(void)
{
    memset(&gen, 0, sizeof(gen));
    memset(&fts_dda, 0, sizeof(fts_dda));
    memset(hist_xy, 0, sizeof(hist_xy));
    memset(hist_z, 0, sizeof(hist_z));
    memset(hist_e, 0, sizeof(hist_e));
    memset(fir_rem, 0, sizeof(fir_rem));
#ifdef FTS_HARMONICS
    memset(fts_hc_dd, 0, sizeof(fts_hc_dd));
    memset(hc_shift, 0, sizeof(hc_shift));
    memset(hc_thresh, 0, sizeof(hc_thresh));
    memset(hc_max, 0, sizeof(hc_max));
    hc_gated = 0;
    HC_ANY(hc_any = 0;)
    memset(fts_hc_gain, 16, sizeof(fts_hc_gain));
    memset(hc_next_gain, 16, sizeof(hc_next_gain));
#endif
    memset(pa_flag, 0, sizeof(pa_flag));
    pa_win_sum = pa_sum_a = pa_sum_b = 0; pa_given = 0; pa_k = 0; pa_live = 0;
#ifdef FTS_HOMING
    z_direct = 0;
#endif
    hist_head = 0; hist_busy = 0; gen_busy = 0; gen_frozen = 0;
    seg_head = seg_tail = 0;
#ifdef FTS_EXCITE
    swap_pend[0] = swap_pend[1] = 0;
    swap_any = 0;
    quiet[0] = quiet[1] = 255;
#endif
    for (uint8_t a = 0; a < FTS_NUM_AXIS; ++a) {
#ifdef FTS_HARMONICS
        fts_dda.cnt[a] = a < FTS_HC_AXES ? 2048 + FTS_HC_BIAS : 2048;
#else
        fts_dda.cnt[a] = 2048;
#endif
    }
    // pass-through: weight 256 (stored as 2 x 128), delayed as fts_compute_taps() does
    // without a shaper, so that the pressure advance window fits
    for (uint8_t a = 0; a < 2; ++a) {
        taps[a].ntaps = 2;
        taps[a].tap[0].delay = taps[a].tap[1].delay = FTS_PA_HALF;
        taps[a].tap[0].weight = taps[a].tap[1].weight = 128;
        taps_ze[a][0].delay = taps_ze[a][1].delay = FTS_PA_HALF;
        taps_ze[a][0].weight = taps_ze[a][1].weight = 128;
    }
    pa_window(FTS_PA_HALF);
#ifdef FTS_HOMING
    tap_len_set();
#endif
}
#endif // FTS_STEPPER || FTS_STANDALONE
