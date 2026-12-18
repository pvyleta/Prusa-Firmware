// Fixed-time-slice stepping core with integer FIR input shaping ("FTS").
// Prototype for the 8-bit Prusa MK3S firmware (ATmega2560, 16 MHz).
//
// Pipeline (see README.md):
//   planner blocks -> [generator: exact step counts per 1 ms tick, per axis]
//                  -> [delay lines + FIR taps = input shaper]
//                  -> [segment queue] -> [fixed-rate DDA step ISR, 16 events per tick]
//
// The core is plain C and compiles unchanged for the host (tests) and for AVR.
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
extern volatile int32_t fts_position[FTS_NUM_AXIS];

// ---- step ISR fast path ------------------------------------------------------------------
typedef struct {
    uint8_t  sub;                   // events left in the current tick
    uint8_t  dir;                   // current direction bits
    uint16_t mag[FTS_NUM_AXIS];     // speed, 1/4096 step per event
    uint16_t cnt[FTS_NUM_AXIS];     // sub-step phase, always < 4096
    uint8_t  done[FTS_NUM_AXIS];    // steps made in this tick
} fts_dda_t;
extern fts_dda_t fts_dda;

#define FTS_DDA_AXIS(a) do { \
        uint16_t m_ = fts_dda.mag[a]; \
        if (m_) { \
            uint16_t c_ = fts_dda.cnt[a] + m_; \
            uint8_t n_ = (uint8_t)(c_ >> 8) >> 4; \
            if (n_) { \
                c_ &= 0x0FFF; \
                fts_dda.done[a] += n_; \
                do { FTS_STEP(a); } while (--n_); \
            } \
            fts_dda.cnt[a] = c_; \
        } \
    } while (0)

// The body of the step ISR: one DDA event. Call FTS_SUB times per tick (16 kHz). Returns 1
// when the tick is used up (or nothing is loaded): then call fts_tick_boundary().
static inline __attribute__((always_inline)) uint8_t fts_dda_event(void)
{
    uint8_t s = fts_dda.sub;
    if (!s) return 1;
    FTS_DDA_AXIS(FTS_X);
    FTS_DDA_AXIS(FTS_Y);
    FTS_DDA_AXIS(FTS_Z);
    FTS_DDA_AXIS(FTS_E);
    fts_dda.sub = --s;
    return !s;
}

#ifdef __cplusplus
}
#endif
#endif
