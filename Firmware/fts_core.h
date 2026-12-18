// Fixed-time-slice stepping core with integer FIR input shaping ("FTS").
// Prototype for the 8-bit Prusa MK3S firmware (ATmega2560, 16 MHz).
//
// Pipeline (see README.md):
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
#define FTS_SUB        16u    // DDA events per tick (16 kHz step ISR while moving)
#define FTS_HIST       64u    // delay line length in ticks (power of 2)
#define FTS_MAX_TAPS   10u    // max FIR taps per axis (3-hump EI needs 9)
#define FTS_SEG_Q      4u     // segment queue length (power of 2)
#define FTS_MAX_RATE   100u   // max dominant-axis steps per tick (=100 kHz)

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
} fts_block_t;

typedef struct {
    uint8_t delay;   // in ticks, < FTS_HIST
    uint8_t weight;  // x/256; the weights of one axis always sum to exactly 256
} fts_tap_t;

typedef struct {
    uint8_t   ntaps;
    fts_tap_t tap[FTS_MAX_TAPS];
} fts_taps_t;

// One time slice for the step ISR: per-axis velocity magnitude in 1/256 step per tick.
typedef struct {
    uint8_t  dir;                   // bit set = negative direction
    uint16_t mag[FTS_NUM_AXIS];
#ifdef FTS_HARMONICS
    int8_t   hc[2];                 // X, Y: share of the compensation table for this speed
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
// Producer: computes one tick and queues it. Returns 0 if the queue is full or there is
// nothing to do. Runs with interrupts enabled, below the step ISR.
uint8_t fts_produce(void);
// Tick boundary: loads the next time slice into the DDA. Call with interrupts disabled when
// fts_dda_event() returned 1. Returns 1 if the next tick is idle (no motion for 1 ms).
uint8_t fts_tick_boundary(void);
// True while steps are still in the pipeline (an empty planner is not enough any more).
uint8_t fts_busy(void);
// Drop everything in the pipeline (quick stop / endstop hit). Position stays exact.
void    fts_flush(void);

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
// True while generated steps are still on their way to the motors (ignores a waiting block).
uint8_t fts_pipeline_busy(void);

// ---- step ISR fast path ------------------------------------------------------------------
typedef struct {
    uint8_t  sub;                   // events left in the current tick
    uint8_t  dir;                   // current direction bits
    uint16_t mag[FTS_NUM_AXIS];     // speed, 1/4096 step per event
    uint16_t cnt[FTS_NUM_AXIS];     // sub-step phase, always < 4096 (X and Y: plus FTS_HC_BIAS)
    uint8_t  done[FTS_NUM_AXIS];    // steps made in this tick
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
// Harmonic compensation for X and Y (build option FTS_HARMONICS): the position at which step k is made is shifted by a
// small amount that depends on k modulo 32, i.e. on the electrical angle of the motor (32
// steps of 1/8 are one electrical period). fts_hc_dd[a][j] is the difference of the shift
// between boundary j and boundary j + 1 in 1/256 step. With all zeros the steps are made
// exactly where they were made before, but the step interrupt is 3 to 5 us slower per event
// than without the option. The sub-step phase of these axes carries a bias so
// that it stays positive.
#define FTS_HC_AXES 2
// Room below zero for the sub-step phase: one step of the table (31 * 16) plus the whole
// shift of a boundary when the gain goes all the way from 0 to 16 or back while the axis
// stays in one cell (127 * 16).
#define FTS_HC_BIAS 2560
#define FTS_HC_TOP  (4096 + FTS_HC_BIAS)
#define FTS_HC_MAX_DD 31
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

// The body of the step ISR: one DDA event. Call FTS_SUB times per tick (16 kHz). Returns 1
// when the tick is used up (or nothing is loaded): then call fts_tick_boundary().
static inline __attribute__((always_inline)) uint8_t fts_dda_event(void)
{
    uint8_t s = fts_dda.sub;
    if (!s) return 1;
#ifdef FTS_HARMONICS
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
