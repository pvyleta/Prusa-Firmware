// Fixed-time-slice stepping core with integer FIR input shaping ("FTS") for the MK3S
// (ATmega2560, 16 MHz). Design notes: prototype/input_shaping/README.md.
//
// Pipeline:
//   planner blocks -> [generator: exact step counts per 1 ms tick, per axis]
//                  -> [delay lines + FIR taps = input shaper]
//                  -> [segment queue] -> [fixed-rate DDA step ISR, 16 events per tick]
//
// The core is plain C and compiles unchanged for the host (tests) and for AVR.
//
// It is compiled in two ways:
//   FTS_STEPPER     inside the firmware (stepper.cpp provides the hooks, positions are kept in
//                   the firmware's count_position[])
//   FTS_STANDALONE  by the test harnesses in prototype/input_shaping
// Without either define the files compile to nothing, so a stock build is unchanged.
#ifndef FTS_CORE_H
#define FTS_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FTS_NUM_AXIS   4
#define FTS_X 0
#define FTS_Y 1
#define FTS_Z 2
#define FTS_E 3

#define FTS_TICK_HZ    1000u  // time slice rate
#define FTS_TICK_COUNTS 2000u // Timer1 counts (2 MHz) per tick, for the AVR code
#define FTS_SUB        16u    // DDA events per tick (16 kHz step ISR while moving)
#define FTS_HIST       64u    // delay line length of X and Y in ticks (power of 2)
#define FTS_HIST_ZE    32u    // Z and E are only delayed (to the centre of the X/Y shapers): their delay stays
                              // below this. Z's line is this long; E's stays FTS_HIST, because the pressure
                              // advance window reaches FTS_PA_HALF ticks beyond E's delay. Do not shorten it.
#define FTS_MAX_TAPS   10u    // max FIR taps per axis (3-hump EI needs 9)
#ifndef FTS_SEG_Q
#if defined(FTS_FINE) || defined(FTS_EVENT)
// With exact step times the step interrupts take more of the CPU, and the producer can be held
// up for about 3.5 ms when the temperature manager (1.4 ms of CPU every 0.27 s) preempts it.
#define FTS_SEG_Q      8u     // segment queue length (power of 2)
#else
#define FTS_SEG_Q      4u     // segment queue length (power of 2)
#endif
#endif
#define FTS_MAX_RATE   100u   // max dominant-axis steps per tick (=100 kHz)
// Pressure advance (the firmware's linear advance K, M900): E gets an extra offset of K times
// its speed, averaged with a triangle 2 * FTS_PA_HALF ticks wide (Buddy's M572 W / Klipper's
// smooth_time, 40 ms by default) that is centred on the delay of E. fts_compute_taps() delays every axis by at least
// FTS_PA_HALF ticks so that the window fits.
#ifndef FTS_PA_HALF
#define FTS_PA_HALF    20u
#endif
#define FTS_PA_MAX     (20u * 256u) // most advance handed on per tick (20 steps = 20 kHz extra)

// Subset of the firmware's block_t that the stepper needs. Field names and
// units are identical to Firmware/planner.h so integration is a 1:1 mapping.
typedef struct {
    uint32_t steps[FTS_NUM_AXIS];   // step count per axis
    uint32_t step_event_count;      // dominant axis step count
    uint8_t  direction_bits;        // bit set = negative direction
    uint32_t accelerate_until;      // step index where acceleration ends
    uint32_t decelerate_after;      // step index where deceleration starts
    uint32_t nominal_rate;          // steps/s
    uint32_t initial_rate;          // steps/s
    uint32_t final_rate;            // steps/s
    uint32_t acceleration_rate;     // accel[steps/s^2] * 2^24 / 2e6 (as in planner.cpp)
    uint8_t  pa;                    // E of this block gets pressure advance (planner: use_advance_lead)
} fts_block_t;

typedef struct {
    uint8_t delay;   // in ticks, < FTS_HIST
    uint8_t weight;  // x/256; the weights of one axis always sum to exactly 256
} fts_tap_t;

typedef struct {
    uint8_t   ntaps;
    fts_tap_t tap[FTS_MAX_TAPS];
} fts_taps_t;

// Axes with the harmonic compensation (FTS_HARMONICS, see below)
// X and Y; Z too with event stepping, which makes every Z step at its own time (issue 69)
#if defined(FTS_HARMONICS) && defined(FTS_EVENT)
#define FTS_HC_AXES 3
#else
#define FTS_HC_AXES 2
#endif

// One time slice for the step ISR: per-axis velocity magnitude in 1/256 step per tick.
typedef struct {
    uint8_t  dir;                   // bit set = negative direction
    uint16_t mag[FTS_NUM_AXIS];
#ifdef FTS_HARMONICS
    int8_t   hc[FTS_HC_AXES];       // X, Y (Z): share of the compensation table for this speed
#endif
#ifdef FTS_FINE
    uint16_t fmul[2];               // X, Y: scale for the step time inside a slot (fts_fine_scale)
    uint8_t  finv[2];
#endif
} fts_seg_t;

// ---- provided by the embedding firmware / test harness -----------------------------------
const fts_block_t *fts_hook_next_block(void);  // NULL when the planner queue is empty
void fts_hook_block_done(void);                // the block returned last is finished
void fts_hook_set_dir(uint8_t axis, uint8_t negative);
// One step pulse on an axis. With double edge stepping (TMC2130 dedge) this is a pin toggle.
#ifndef FTS_STEP
void fts_hook_step(uint8_t axis);
#define FTS_STEP(axis) fts_hook_step(axis)
#endif

// ---- API ---------------------------------------------------------------------------------
void    fts_init(void);
// Install new FIR taps. Only takes effect while the pipeline is empty; returns 0 if busy.
uint8_t fts_set_taps(const fts_taps_t taps[FTS_NUM_AXIS]);
#ifdef FTS_EXCITE
// Changes the X and Y shapers while printing, without a stop. The change waits, as long as it
// takes, for a moment the axis is still for one shaper length (a layer change, a Z move): then it
// has no effect on the motion at all. Until then the old shaper stays. Returns 1 accepted, 0 the
// last change still waits (try later), 2 Z or E would need a new delay (only fts_set_taps() at a
// standstill can do that).
uint8_t fts_set_taps_live(const fts_taps_t t[FTS_NUM_AXIS]);
#endif
// Producer: computes one tick and queues it. Returns 0 if the queue is full or there is
// nothing to do. Runs with interrupts enabled, below the step ISR.
uint8_t fts_produce(void);
// Tick boundary: loads the next time slice into the DDA. Call with interrupts disabled when
// fts_dda_event() returned 1. Returns 1 if the next tick is idle (no motion for 1 ms).
uint8_t fts_tick_boundary(void);
#ifdef FTS_EVENT
// Event-driven stepping (experimental, build option FTS_EVENT): no fixed-rate DDA. Once per
// tick, for each axis, the steps of that tick: n steps, the first t1 after the tick start, then
// every dt. Times in 1/256 of a timer count (0.5 us / 256). The speed is constant inside a tick,
// so the steps are evenly spaced; the phase carries over exactly as in the DDA.
typedef struct {
    uint32_t t1[FTS_NUM_AXIS];
    uint32_t dt[FTS_NUM_AXIS];
    uint8_t  n[FTS_NUM_AXIS];
    uint8_t  dir;       // bit set = negative, for the axes with steps
#ifdef FTS_HARMONICS
    // X and Y with the harmonic compensation: the steps are not evenly spaced. Step k + 1
    // follows step k after dt - fts_hc_dd[a][j_k] * q (1/256 count), j_0 = j, j_k+1 = j_k + 1
    // (moving up) or - 1 (down), modulo 32. q = 0: evenly spaced. Where q is not 0, dt holds
    // dt + 32 q, so that the step interrupt multiplies only unsigned values ((dd + 32) * q).
    uint16_t q[FTS_HC_AXES];
    uint8_t  j[FTS_HC_AXES];
#endif
} fts_ev_out_t;
// Returns 1 when nothing was queued (an empty tick). Counts the steps into fts_position.
uint8_t fts_event_boundary(fts_ev_out_t *o);
#endif
// True while steps are still in the pipeline (an empty planner is not enough any more).
uint8_t fts_busy(void);
// The pressure advance in the E position, in steps: the motor is ahead of the print's E by this
// much. It is no part of where the print is in E (stock linear advance does not count its steps
// either): a pause, a crash or a power panic must not save it, or the first move after the resume
// would take it back while the advance builds up anew. Advance handed on in the last few ticks
// and not stepped yet is in it too: a few steps at most, while E accelerates. Call with
// interrupts disabled.
int32_t fts_pa_steps(void);
// Drop everything in the pipeline (quick stop / endstop hit). Position stays exact.
void    fts_flush(void);
// Pressure advance K in 1/10000 s (= mm of filament per mm/s of filament speed, the unit of
// M900 K), at most 10000. Takes effect at once; a change is spread out at FTS_PA_MAX per tick,
// and the advance still returns to exactly zero when E stops. Call from the producer's context
// or with interrupts disabled.
void    fts_set_pa(uint16_t k);
// Half width of the triangle the E speed is averaged with, in ticks, at most FTS_PA_HALF (more is
// taken as FTS_PA_HALF; 0 = no averaging). Taken over once no advanced E is in the window.
// Interrupts disabled.
void    fts_set_pa_half(uint8_t half);

#ifdef FTS_EXCITE
// Resonance test (build option ACCEL_ADXL345, issue #88): a sine on one axis, added to the
// generator, without the planner. The position offset is amp * sin(phase) in 1/256 step; the
// phase advances by dphase / 65536 of a cycle per tick (f = dphase * 1000 / 65536 Hz). A new
// amplitude is reached gradually (FTS_EXC_RAMP ticks from 0 to full), the frequency changes
// with a continuous phase. Once the amplitude has come back to 0 the offset is exactly 0 again
// and the excitation ends by itself: the axis stands where it started.
// Call with interrupts disabled. fts_flush() stops it at once.
#define FTS_EXC_RAMP 64u // fts_excite() shifts by 6
void    fts_excite(uint8_t axis, uint16_t dphase, uint16_t amp);
uint8_t fts_exciting(void);
// The steps are whole steps: with a few steps of amplitude A the motion made is a staircase
// whose fundamental is (4 / pi) * sum over k >= 1 with k - 1/2 < A of sqrt(1 - ((k - 1/2) / A)^2),
// not A (host/exc_test.c: within 5 % at the sweep's frequencies, which are kept off whole Hz so
// that they do not lock to the 1 ms tick).
// sin(ph * 2 pi / 65536) * 32767 (table of 256 steps per cycle)
int16_t fts_sine(uint16_t ph);
#endif

// Step position. Updated at tick boundaries, so it trails the pins by less than 1 ms.
#ifdef FTS_STEPPER
#ifndef __cplusplus // C++ code gets it from stepper.h (C++ linkage, same symbol)
extern volatile long count_position[FTS_NUM_AXIS]; // the firmware's own step counters
#endif
#define fts_position count_position
#else
extern volatile int32_t fts_position[FTS_NUM_AXIS];
#endif
// Position at the generator: where the motors will be once the pipeline has drained. Only the
// producer writes it; it is valid while the pipeline is busy.
extern int32_t fts_gen_position[FTS_NUM_AXIS];
// Stop the generator where it is and let the pipeline run empty. Unlike fts_flush() the
// motors end exactly at fts_gen_position, at the cost of the pipeline delay.
void    fts_freeze(uint8_t on);
#ifdef FTS_HOMING
// Z without its delay (build option FTS_HOMING). Z is delayed to the centre of the X / Y shapers so
// that it keeps its place in a move with X, Y or E. A move of Z alone from rest (homing, the probing
// of G80) needs no delay: with it every such move starts that much later, and its end is waited for
// longer still. Switch only while fts_busy() is 0; while it is on, a block that moves another axis
// must wait for fts_busy() to be 0 (fts_hook_next_block() returns NULL until then).
// on = 3: X, Y and E undelayed and unshaped as well, for homing and probing moves
// (BLOCK_FLAG_FTS_DIRECT). The stock interrupt ran them unshaped too; shaped, each starts late and its
// end is waited for 64 ms longer. The same rule for switching; fts_z_is_direct() returns the mode (2 after fts_direct_all()).
void    fts_z_direct(uint8_t on);
uint8_t fts_z_is_direct(void);
// Every axis without delay, shaper and pressure advance, until fts_init(): for the last moves of a
// power panic (retract, Z lift, X park), which must be over while the capacitors still hold. Call
// with the pipeline flushed.
void    fts_direct_all(void);
#endif
// True while generated steps are still on their way to the motors (ignores a waiting block).
uint8_t fts_pipeline_busy(void);
// Ticks produced so far (modulo 256), to tell when the motion of a block has been stepped:
// fts_e_tick() is the tick that steps the E generated in the tick being built (E is delayed to
// the centre of the X / Y shapers), fts_ticks_stepped() the last tick whose steps have all
// been made (interrupts off).
extern uint8_t fts_ticks;
uint8_t fts_e_tick(void);
uint8_t fts_ticks_stepped(void);

// ---- step ISR fast path ------------------------------------------------------------------
typedef struct {
    uint8_t  sub;                   // events left in the current tick
    uint8_t  dir;                   // current direction bits
    uint16_t mag[FTS_NUM_AXIS];     // speed, 1/4096 step per event
    uint16_t cnt[FTS_NUM_AXIS];     // sub-step phase, always < 4096 (X and Y: plus FTS_HC_BIAS)
    uint8_t  done[FTS_NUM_AXIS];    // steps made in this tick
#ifdef FTS_FINE
    uint16_t fmul[2];               // X, Y: see fts_fine_off()
    uint8_t  finv[2];
#endif
} fts_dda_t;
extern fts_dda_t fts_dda;

// Pause between two steps of one axis inside one DDA event (only above 16 kHz step rate).
#ifndef FTS_STEP_GAP
#define FTS_STEP_GAP()
#endif

#define FTS_DDA_AXIS(a) do { \
        uint16_t m_ = fts_dda.mag[a]; \
        if (m_) { \
            uint16_t c_ = fts_dda.cnt[a] + m_; \
            uint8_t n_ = (uint8_t)(c_ >> 8) >> 4; \
            if (n_) { \
                c_ &= 0x0FFF; \
                fts_dda.done[a] += n_; \
                for (;;) { FTS_STEP(a); if (!--n_) break; FTS_STEP_GAP(); } \
            } \
            fts_dda.cnt[a] = c_; \
        } \
    } while (0)

#ifdef FTS_HARMONICS
// Harmonic compensation for X and Y (build option FTS_HARMONICS, M594): the position at which
// step k is made is shifted by a small amount that depends on k modulo 32, i.e. on the
// electrical angle of the motor (32 steps of 1/8 are one electrical period). fts_hc_dd[a][j]
// is the difference of the shift between boundary j and boundary j + 1 in 1/256 step. With
// all zeros the steps are made exactly where they were made before, but the step interrupt is
// 3 to 5 us slower per event than without the option. The sub-step phase of these axes
// carries a bias so that it stays positive.
// FTS_HC_AXES: see the top of this file
// Room below zero for the sub-step phase: one step of the table (31 * 16) plus the whole
// shift of a boundary when the gain goes all the way from 0 to 16 or back while the axis
// stays in one cell (127 * 16).
#define FTS_HC_BIAS 2560
#define FTS_HC_TOP  (4096 + FTS_HC_BIAS)
#define FTS_HC_MAX_DD 31 // largest |fts_hc_dd|, see FTS_HC_BIAS
extern int8_t  fts_hc_dd[FTS_HC_AXES][32];
extern uint8_t fts_hc_idx[FTS_HC_AXES];
// Install a table: d[j] is the shift of the boundary between index j and j + 1 in 1/256 step.
// The axis must stand still with an empty pipeline; call with interrupts disabled. The
// present position becomes index 0.
void fts_hc_set(uint8_t axis, const int8_t *d);
// The table is applied in quarters (fts_hc_gain 0, 4, 8, 12, 16) that follow the speed of the
// axis, one quarter per tick: nothing below `from`, all of it from `full` on, nothing again
// from `max` on (0 = no upper limit). Speeds in 1/256 step per tick. from = full = max = 0:
// always all of it. Same conditions as fts_hc_set(); call it before fts_hc_set().
// The producer works out the share for every time slice; the tick boundary only takes it
// over, for one axis per tick, so its time with interrupts off stays bounded.
void fts_hc_gate(uint8_t axis, uint16_t from, uint16_t full, uint16_t max);
extern int8_t fts_hc_gain[FTS_HC_AXES];
// Steps made outside the DDA (the stock interrupt) move fts_hc_idx only. Before the DDA runs
// again from standstill, this puts the sub-step phase of X and Y back in line with the index.
// Call with interrupts disabled and an empty pipeline.
void fts_hc_rest(void);
void fts_hc_move_idx(uint8_t a, int8_t d);
#define FTS_HC_STEP(a, j) ((int16_t)fts_hc_dd[a][j] * (int16_t)fts_hc_gain[a]) // one 8 x 8 bit multiply

#define FTS_DDA_AXIS_HC(a) do { \
        uint16_t m_ = fts_dda.mag[a]; \
        if (m_) { \
            uint16_t c_ = fts_dda.cnt[a] + m_; \
            if (c_ >= FTS_HC_TOP) { \
                uint8_t i_ = fts_hc_idx[a]; \
                for (;;) { \
                    FTS_STEP(a); \
                    ++fts_dda.done[a]; \
                    if (fts_dda.dir & (1 << (a))) { i_ = (i_ - 1) & 31; c_ += FTS_HC_STEP(a, (i_ - 1) & 31); } \
                    else { c_ += FTS_HC_STEP(a, i_); i_ = (i_ + 1) & 31; } \
                    c_ -= 4096; \
                    if (c_ < FTS_HC_TOP) break; \
                    FTS_STEP_GAP(); \
                } \
                fts_hc_idx[a] = i_; \
            } \
            fts_dda.cnt[a] = c_; \
        } \
    } while (0)
#endif //FTS_HARMONICS

#ifdef FTS_FINE
// Exact step times for X and Y (build option FTS_FINE). Without it a step is made at the DDA
// event after the sub-step phase crossed a whole step, so its time is rounded to the 62.5 us
// grid. With it the DDA event works one slot ahead and works out where inside that slot the
// phase crosses: at (top - cnt) / mag of the slot. The embedding firmware makes the step at
// that time from a timer compare:
//   FTS_FINE_STEP(axis, off, n): n steps of X or Y (0, 1) at off/125 of the slot that starts one
//   slot period after this DDA event (n is 2 only now and then with the harmonic compensation
//   between 14 and 16 kHz: the second step follows at once). The direction for them is the one
//   in fts_dda.dir at the time of the call.
//   FTS_FINE_DIRECT(axis, n): an axis at FTS_FINE_FAST or faster is not timed (it would cost an
//   interrupt per step): its n steps go at the start of that slot, as on the plain grid.
//   FTS_FINE_FAST is 8 kHz because timing every step up to 16 kHz costs too much CPU (93 % instead
//   of 67 % for a 220 mm/s diagonal in the harness), and at high step rates the rounding to the
//   grid is a smaller share of the step period anyway.
// Z and E keep stepping in the DDA event itself.
//
// off = (top - cnt) * 125 / mag without a division: mag is scaled by 2^sh into 2048..4095
// (slower axes) and the distance d = top - cnt the same way, then
//   dh  = (d << sh) / 16          = high byte of d * fmul, fmul = 16 << sh (fits: d <= mag)
//   off = dh * finv / 256,          finv = 125 * 4096 / (mag << sh)  (125..250)
// Two multiplies, no loop. The error is below 2 timer counts (1 us), see host/fine_test.c.
// Above 16 kHz (mag >= 4096) only the first step of a slot is timed, and d can reach 4096.
#define FTS_FINE_SLOT 125u          // timer counts (0.5 us) per DDA event
typedef struct {
    uint8_t mask;   // bit per axis (X 1, Y 2): a timed step in the next slot
    uint8_t dmask;  // bit per axis: steps on the grid (fast axis)
    uint8_t off[2]; // timed: offset inside the slot, timer counts
    uint8_t n[2];   // number of steps
} fts_fine_out_t;
#define FTS_FINE_STEP(a, o_, n_) do { fo->mask |= 1 << (a); fo->off[a] = (o_); fo->n[a] = (n_); } while (0)
#define FTS_FINE_DIRECT(a, n_) do { fo->dmask |= 1 << (a); fo->n[a] = (n_); } while (0)
#ifndef FTS_FINE_FAST
#define FTS_FINE_FAST 2048u         // mag from which X and Y step on the grid again (8 kHz)
#endif
void fts_fine_scale(uint16_t mag, uint16_t *mul, uint8_t *inv);
static inline __attribute__((always_inline)) uint8_t fts_fine_off(uint16_t d, uint16_t mul, uint8_t inv)
{
    const uint8_t dh = (d >= 4096) ? 255 : (uint8_t)((uint16_t)(d * mul) >> 8);
    const uint8_t r = (uint8_t)(((uint16_t)dh * inv + 128) >> 8);
    return r < FTS_FINE_SLOT ? r : FTS_FINE_SLOT - 1;
}

#define FTS_DDA_AXIS_FINE(a) do { \
        uint16_t m_ = fts_dda.mag[a]; \
        if (m_) { \
            uint16_t c0_ = fts_dda.cnt[a]; \
            uint16_t c_ = c0_ + m_; \
            if (c_ >= 4096) { \
                uint8_t n_ = (uint8_t)(c_ >> 8) >> 4; \
                c_ &= 0x0FFF; \
                fts_dda.done[a] += n_; \
                if (m_ < FTS_FINE_FAST) FTS_FINE_STEP(a, fts_fine_off(4096 - c0_, fts_dda.fmul[a], fts_dda.finv[a]), n_); \
                else FTS_FINE_DIRECT(a, n_); \
            } \
            fts_dda.cnt[a] = c_; \
        } \
    } while (0)

#ifdef FTS_HARMONICS
#define FTS_DDA_AXIS_HC_FINE(a) do { \
        uint16_t m_ = fts_dda.mag[a]; \
        if (m_) { \
            uint16_t c0_ = fts_dda.cnt[a]; \
            uint16_t c_ = c0_ + m_; \
            if (c_ >= FTS_HC_TOP) { \
                uint8_t i_ = fts_hc_idx[a]; \
                uint8_t n_ = 0; \
                for (;;) { \
                    ++n_; \
                    if (fts_dda.dir & (1 << (a))) { i_ = (i_ - 1) & 31; c_ += FTS_HC_STEP(a, (i_ - 1) & 31); } \
                    else { c_ += FTS_HC_STEP(a, i_); i_ = (i_ + 1) & 31; } \
                    c_ -= 4096; \
                    if (c_ < FTS_HC_TOP) break; \
                } \
                fts_hc_idx[a] = i_; \
                fts_dda.done[a] += n_; \
                if (m_ < FTS_FINE_FAST) FTS_FINE_STEP(a, fts_fine_off(FTS_HC_TOP - c0_, fts_dda.fmul[a], fts_dda.finv[a]), n_); \
                else FTS_FINE_DIRECT(a, n_); \
            } \
            fts_dda.cnt[a] = c_; \
        } \
    } while (0)
#endif
#endif //FTS_FINE

// The body of the step ISR: one DDA event. Call FTS_SUB times per tick (16 kHz). Returns 1
// when the tick is used up (or nothing is loaded): then call fts_tick_boundary().
// With FTS_FINE it is fts_dda_event_fine(fo), fo->mask and fo->dmask cleared by the caller.
#ifdef FTS_FINE
static inline __attribute__((always_inline)) uint8_t fts_dda_event_fine(fts_fine_out_t *fo)
#else
static inline __attribute__((always_inline)) uint8_t fts_dda_event(void)
#endif
{
    uint8_t s = fts_dda.sub;
    if (!s) return 1;
#if defined(FTS_FINE) && defined(FTS_HARMONICS)
    FTS_DDA_AXIS_HC_FINE(FTS_X);
    FTS_DDA_AXIS_HC_FINE(FTS_Y);
#elif defined(FTS_FINE)
    FTS_DDA_AXIS_FINE(FTS_X);
    FTS_DDA_AXIS_FINE(FTS_Y);
#elif defined(FTS_HARMONICS)
    FTS_DDA_AXIS_HC(FTS_X);
    FTS_DDA_AXIS_HC(FTS_Y);
#else
    FTS_DDA_AXIS(FTS_X);
    FTS_DDA_AXIS(FTS_Y);
#endif
    FTS_DDA_AXIS(FTS_Z);
    FTS_DDA_AXIS(FTS_E);
    fts_dda.sub = --s;
    return !s;
}

#ifdef __cplusplus
}
#endif
#endif
