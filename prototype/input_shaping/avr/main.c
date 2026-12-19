// AVR harness for fts_core on an ATmega2560 at 16 MHz (the Einsy's MCU), meant for simavr.
// It wires the core to Timer1 the way the firmware integration would:
//   TIMER1_COMPA: step ISR, 16 kHz while moving, 1 kHz while idle
//   TIMER1_COMPB: producer, runs with interrupts enabled so the step ISR can preempt it
// Step pins are on PORTC0..3 and toggled (double edge stepping), like on the Einsy.
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <string.h>
// toggle = one step with double edge stepping
#define FTS_STEP(axis) (PINC = (uint8_t)(1 << (axis)))
#include "fts_core.h"
#ifdef FTS_FINE
// Exact step times for X and Y, the same code as in the firmware (Firmware/fts_fine_avr.h)
#define FTS_FINE_DIR_XOR 0 // direction pin high = negative
#define FTS_FINE_IMPLEMENTATION
#include "fts_fine_avr.h"
#endif

#define TEST_PROGMEM PROGMEM
#include BLOCKS_H

#include "taps.h" // generated: static const fts_taps_t test_taps[4]
#ifdef FTS_HC_GATE_TEST
#include "../host/hc_gate_setup.h"
#endif

volatile uint32_t spin;       // stands in for the main loop
volatile uint8_t  producing;
static volatile uint16_t blk_idx;
static fts_block_t cur;

const fts_block_t *fts_hook_next_block(void)
{
    if (blk_idx >= TEST_NBLOCKS) return 0;
    memcpy_P(&cur, &test_blocks[blk_idx], sizeof(cur));
    return &cur;
}
void fts_hook_block_done(void) { ++blk_idx; }
void fts_hook_set_dir(uint8_t axis, uint8_t negative)
{
#ifdef FTS_EVENT
    (void)axis; (void)negative; return; // set with each step, see TIMER1_COMPA
#endif
#ifdef FTS_FINE
    if (axis < 2) return; // set with the step itself, see TIMER1_COMPA
    // the timed steps write PORTL from an interrupt, and the boundary runs with interrupts on
    const uint8_t sreg = SREG;
    cli();
    if (negative) PORTL |= (uint8_t)(1 << axis); else PORTL &= (uint8_t)~(1 << axis);
    SREG = sreg;
    return;
#endif
    if (negative) PORTL |= (uint8_t)(1 << axis); else PORTL &= (uint8_t)~(1 << axis);
}

#if defined(FTS_EVENT)
// Event-driven stepping: every step at its exact time. X and Y have their own compare channel
// and a hand-written interrupt (avr/ev_isr.S: compare A for X, compare C for Y). Compare B
// plans each 1 ms tick 1 ms ahead (the tick boundary), runs the producer, and makes the Z and E
// steps (few, so a slower search in C is fine).
// Times: 24 bits, 1/256 timer count (the upper 16 bits are timer counts).
typedef struct { __uint24 t, dt; uint8_t n, dir; } evax_t;
#define EVQ 4
evax_t ev_act[4];                   // the tick being stepped, per axis
evax_t ev_q[4][EVQ];                // ticks planned ahead, per axis
uint8_t ev_qh[4], ev_qt[4];
static uint16_t ev_tick;            // timer count at which the next tick boundary is due
volatile uint8_t ev_dbg[4];
#define EV_AHEAD 2000               // a tick is planned this long before it starts

static inline int16_t ev_to(uint16_t t) { return (int16_t)(t - TCNT1); }

#ifndef FTS_EVENT_ASM
// The same step interrupts as avr/ev_isr.S, in C, to compare what compilers make of them.
#define EV_SPIN 6
static inline __attribute__((always_inline)) void ev_axis_isr(uint8_t k, volatile uint16_t *ocr)
{
    evax_t *e = &ev_act[k];
    if (!e->n) return;
    uint16_t t = (uint16_t)(e->t >> 8);
    for (;;) {
        int16_t d = (int16_t)(t - TCNT1);
        if (d > 0) {
            if (d > EV_SPIN) { *ocr = t; return; }
            while ((int16_t)(t - TCNT1) > 0) {}
        }
        PINC = (uint8_t)(1 << k);
        e->t += e->dt;
        t = (uint16_t)(e->t >> 8);
        if (--e->n) continue;
        const uint8_t qt = ev_qt[k];
        if (qt == ev_qh[k]) return;
        *e = ev_q[k][qt];
        ev_qt[k] = (qt + 1) & (EVQ - 1);
        const uint8_t bit = (uint8_t)(1 << k);
        PORTL = (PORTL & (uint8_t)~bit) | (e->dir & bit);
        t = (uint16_t)(e->t >> 8);
    }
}
ISR(TIMER1_COMPA_vect) { ev_axis_isr(0, &OCR1A); }
ISR(TIMER1_COMPC_vect) { ev_axis_isr(1, &OCR1C); }
#endif

// Load a tick into an idle axis. For X and Y with interrupts off (their step interrupts read
// it); Z and E belong to compare B alone, which is masked while it runs.
static void ev_load(uint8_t a, const evax_t *e)
{
    ev_act[a] = *e;
    const uint8_t bit = (uint8_t)(1 << a);
    const uint8_t sreg = SREG;
    cli();
    PORTL = (PORTL & (uint8_t)~bit) | (e->dir & bit); // its first step is still ahead
    SREG = sreg;
}

// Z and E: makes their due steps, returns the time of the next one, or t_max if that is earlier
static uint16_t ev_slow_axes(uint16_t t_max)
{
    for (uint8_t a = 2; a < 4; ++a) {
        evax_t *e = &ev_act[a];
        for (;;) {
            if (!e->n) {
                const uint8_t qt = ev_qt[a];
                if (qt == ev_qh[a]) break;
                ev_load(a, &ev_q[a][qt]);
                ev_qt[a] = (qt + 1) & (EVQ - 1);
            }
            const uint16_t t = (uint16_t)(e->t >> 8);
            if (ev_to(t) > 0) { if ((int16_t)(t - t_max) < 0) t_max = t; break; }
            PINC = (uint8_t)(1 << a);
            e->t += e->dt;
            --e->n;
        }
    }
    return t_max;
}

// The tick that starts EV_AHEAD from now, into each axis' queue. Written with interrupts on
// (the step interrupts read only the entries before the queue head), handed over by moving the
// heads with them off. An idle X or Y gets its compare just ahead: its interrupt then takes the
// tick from the queue.
static void ev_plan_tick(void)
{
    // room for one more tick on every axis, or plan nothing now: the motion waits a tick
    // (late, never lost)
    for (uint8_t a = 0; a < 4; ++a) if (((ev_qh[a] + 1) & (EVQ - 1)) == ev_qt[a]) { ++ev_dbg[0]; return; }
    const uint16_t t0 = ev_tick + EV_AHEAD;
    fts_ev_out_t o;
    const uint8_t idle = fts_event_boundary(&o);
    if (idle) { if (blk_idx < TEST_NBLOCKS) ++ev_dbg[1]; return; }
    uint8_t h[4];
    for (uint8_t a = 0; a < 4; ++a) {
        h[a] = ev_qh[a];
        if (!o.n[a]) continue;
        evax_t *e = &ev_q[a][h[a]];
        e->t = ((__uint24)t0 << 8) + (__uint24)o.t1[a];
        e->dt = (__uint24)o.dt[a]; e->n = o.n[a]; e->dir = o.dir;
        h[a] = (h[a] + 1) & (EVQ - 1);
    }
    cli();
    ev_qh[0] = h[0]; ev_qh[1] = h[1]; ev_qh[2] = h[2]; ev_qh[3] = h[3];
    if (o.n[0] && !ev_act[0].n) OCR1A = TCNT1 + 3;
    if (o.n[1] && !ev_act[1].n) OCR1C = TCNT1 + 3;
    sei();
}

// Tick boundary (1 ms), Z and E steps, then the producer. Interrupts on from the start (its
// own flag is cleared, the next match is at least 1 ms away), so that its register saving does
// not delay X and Y steps. Masked until it has set its next time.
ISR(TIMER1_COMPB_vect, ISR_NOBLOCK)
{
    TIMSK1 &= (uint8_t)~_BV(OCIE1B);
    uint8_t ticked = 0;
    if (ev_to(ev_tick) <= 0) {
        ev_plan_tick();
        ev_tick += 2000;
        ticked = 1;
    }
    const uint16_t nx = ev_slow_axes(ev_tick);
    cli();
    TIMSK1 |= _BV(OCIE1B);
    OCR1B = nx;
    if (ev_to(nx) < 3) OCR1B = TCNT1 + 3;
    if (!ticked || producing) return;
    producing = 1;
    sei();
    while (fts_produce()) {}
    cli();
    producing = 0;
}

#elif !defined(FTS_FINE)
// Step ISR: only the DDA fast path. Short, so nothing else needs to be polled from here.
ISR(TIMER1_COMPA_vect)
{
    if (fts_dda_event()) {
        // tick used up: run the boundary handler next. As in the firmware, its compare match
        // is put just ahead of the timer, so it does not depend on how long this ISR took.
        OCR1B = TCNT1 + 8;
        TIMSK1 |= _BV(OCIE1B);
    }
}

// Tick boundary + producer. The boundary part runs with interrupts off (a few microseconds),
// the producer with interrupts on so the step ISR preempts it.
ISR(TIMER1_COMPB_vect)
{
    TIMSK1 &= (uint8_t)~_BV(OCIE1B);
    OCR1A = fts_tick_boundary() ? 1999 : 124;
    if (TCNT1 >= OCR1A) TCNT1 = OCR1A - 1; // late: do not let the timer run past the new TOP
    if (producing) return;
    producing = 1;
    sei();
    while (fts_produce()) {}
    cli();
    producing = 0;
}

#else //FTS_FINE
FTS_FINE_COMPA_ISR()

// DDA event, one slot ahead of the steps it schedules. Interrupts stay on, so that the timed
// steps are not held up by it.
ISR(TIMER1_COMPC_vect)
{
    fts_fine_event_begin();
    sei();
    fts_fine_event_end(fts_fine_event());
}

// Tick boundary, then the producer. The DDA event is masked meanwhile, the timed steps are not.
ISR(TIMER1_COMPB_vect)
{
    TIMSK1 &= (uint8_t)~_BV(OCIE1B);
    sei();
    const uint8_t idle = fts_tick_boundary();
    cli();
    fts_fine_event_next(idle);
    if (producing) return;
    producing = 1;
    sei();
    while (fts_produce()) {}
    cli();
    producing = 0;
}
#endif //FTS_FINE

int main(void)
{
    DDRB = 0xFF; DDRC = 0xFF; DDRL = 0xFF;
    fts_init();
    fts_set_taps(test_taps);
#ifdef FTS_HC_GATE_TEST
    hc_gate_setup();
#endif
    TCCR1A = 0;
#if defined(FTS_EVENT)
    TCCR1B = _BV(CS11); // free running, 2 MHz
    OCR1B = 2000; ev_tick = 2000;
    OCR1A = 0; OCR1C = 0;
    TIMSK1 = _BV(OCIE1A) | _BV(OCIE1B) | _BV(OCIE1C);
#elif defined(FTS_FINE)
    TCCR1B = _BV(CS11); // free running, 2 MHz
    fts_fine_slot = 2000; OCR1C = fts_fine_slot;
    TIMSK1 = _BV(OCIE1C);
#else
    TCCR1B = _BV(WGM12) | _BV(CS11); // CTC, 2 MHz
    OCR1A = 1999; OCR1B = 20;
    TIMSK1 = _BV(OCIE1A);
#endif
    PORTB |= 1; // started
    sei();
    for (;;) {
        spin++;
        if (blk_idx >= TEST_NBLOCKS && !fts_busy()) PORTB |= 2; // all done
    }
}
