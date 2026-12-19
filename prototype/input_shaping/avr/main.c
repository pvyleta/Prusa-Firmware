// AVR harness for fts_core on an ATmega2560 at 16 MHz (the Einsy's MCU), meant for simavr.
// It wires the core to Timer1 the way the firmware integration would:
//   TIMER1_COMPA: step ISR, 16 kHz while moving, 1 kHz while idle
//   TIMER1_COMPB: producer, runs with interrupts enabled so the step ISR can preempt it
// Step pins are on PORTC0..3 and toggled (double edge stepping), like on the Einsy.
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <string.h>
#include <util/delay_basic.h>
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
#define EV_KICK 3                   // a compare this many counts ahead of the timer still matches
#define NOINLINE __attribute__((noinline))
#define INLINE static inline __attribute__((always_inline))

// The timer, read where interrupts are on. The step interrupts use the 16 bit timer registers
// too, and those share one temporary high byte: an interrupt between the two halves of a read
// here would give this read the wrong high byte (256 counts ahead).
INLINE uint16_t ev_now(void) { cli(); const uint16_t t = TCNT1; sei(); return t; }

#ifndef FTS_EVENT_ASM
// The same step interrupts as avr/ev_isr.S, in C, to compare what compilers make of them.
// (There the timer count of t is kept in the compare register alone.)
#define EV_SPIN 6
INLINE void ev_axis_isr(uint8_t k, volatile uint16_t *ocr)
{
    evax_t *e = &ev_act[k];
    uint16_t t = *ocr;              // the time of the next step whenever n is not 0
    if (!e->n) goto next;
    if ((int16_t)(TCNT1 - t) < -EV_SPIN) return; // a stale match
    for (;;) {
        while ((int16_t)(TCNT1 - t) < 0) {}
        PINC = (uint8_t)(1 << k);
        if (--e->n) e->t += e->dt;
        else {
next:;
            const uint8_t qt = ev_qt[k];
            if (qt == ev_qh[k]) return;
            *e = ev_q[k][qt];
            ev_qt[k] = (qt + 1) & (EVQ - 1);
            const uint8_t bit = (uint8_t)(1 << k);
            PORTL = (PORTL & (uint8_t)~bit) | (e->dir & bit);
        }
        t = (uint16_t)(e->t >> 8);
        *ocr = t;                   // first the compare, then the timer: see ev_isr.S
        if ((int16_t)(TCNT1 - t) < -EV_SPIN) return;
    }
}
ISR(TIMER1_COMPA_vect) { ev_axis_isr(0, &OCR1A); }
ISR(TIMER1_COMPC_vect) { ev_axis_isr(1, &OCR1C); }
#endif

// Z or E (they belong to compare B alone, which is masked while it runs): makes the due steps,
// returns the time of the next one, or t_max if that is earlier
INLINE uint16_t ev_slow_axis(uint8_t a, uint16_t t_max)
{
    evax_t *e = &ev_act[a];
    const uint8_t bit = (uint8_t)(1 << a);
    for (;;) {
        if (!e->n) {
            const uint8_t qt = ev_qt[a];
            if (qt == ev_qh[a]) return t_max;
            *e = ev_q[a][qt];
            ev_qt[a] = (qt + 1) & (EVQ - 1);
            cli();                  // the step interrupts write this port too
            PORTL = (PORTL & (uint8_t)~bit) | (e->dir & bit); // its first step is still ahead
            sei();
        }
        const uint16_t t = (uint16_t)(e->t >> 8);
        if ((int16_t)(t - ev_now()) > 0) return (int16_t)(t - t_max) < 0 ? t : t_max;
        PINC = bit;
        e->t += e->dt;
        --e->n;
    }
}

// one axis' part of a tick into its queue; returns the new queue head
INLINE uint8_t ev_queue(uint8_t a, const fts_ev_out_t *o, uint16_t t0)
{
    const uint8_t h = ev_qh[a];
    if (!o->n[a]) return h;
    evax_t *e = &ev_q[a][h];
    e->t = ((__uint24)t0 << 8) + (__uint24)o->t1[a];
    e->dt = (__uint24)o->dt[a]; e->n = o->n[a]; e->dir = o->dir;
    return (h + 1) & (EVQ - 1);
}

INLINE uint8_t ev_full(uint8_t a) { return (uint8_t)((ev_qh[a] + 1) & (EVQ - 1)) == ev_qt[a]; }

// The tick that starts EV_AHEAD from now, into each axis' queue. Written with interrupts on
// (the step interrupts read only the entries before the queue head), handed over by moving the
// heads with them off. An idle X or Y gets its compare just ahead: its interrupt then takes the
// tick from the queue.
static NOINLINE void ev_plan_tick(void)
{
    // room for one more tick on every axis, or plan nothing now: the motion waits a tick
    // (late, never lost)
    if (ev_full(0) || ev_full(1) || ev_full(2) || ev_full(3)) { ++ev_dbg[0]; return; }
    const uint16_t t0 = ev_tick + EV_AHEAD;
    fts_ev_out_t o;
    const uint8_t idle = fts_event_boundary(&o);
    if (idle) { if (blk_idx < TEST_NBLOCKS) ++ev_dbg[1]; return; }
    const uint8_t h0 = ev_queue(0, &o, t0), h1 = ev_queue(1, &o, t0);
    ev_qh[2] = ev_queue(2, &o, t0); // Z and E: read by compare B only
    ev_qh[3] = ev_queue(3, &o, t0);
    cli();
    ev_qh[0] = h0; ev_qh[1] = h1;
    if (o.n[0] && !ev_act[0].n) OCR1A = TCNT1 + EV_KICK;
    if (o.n[1] && !ev_act[1].n) OCR1C = TCNT1 + EV_KICK;
    sei();
}

// The producer, below everything else: compare B is let in again meanwhile (the next tick
// boundaries, Z and E steps), and masked again before this returns.
static NOINLINE void ev_produce(void)
{
    producing = 1;
    cli();
    TIMSK1 |= _BV(OCIE1B);
    if ((int16_t)(OCR1B - TCNT1) < EV_KICK) OCR1B = TCNT1 + EV_KICK;
    sei();
    while (fts_produce()) {}
    cli();
    TIMSK1 &= (uint8_t)~_BV(OCIE1B);
    producing = 0;
    sei();
}

// Compare B: the tick boundary (1 ms), Z and E steps, then the producer. Called with interrupts
// on and compare B masked, and returns like that: X and Y steps are not held up, and compare B
// is never entered more than twice (once from inside the producer).
// The caller lets compare B in again only together with its return from the interrupt (and
// sets the compare just ahead if its time has passed meanwhile): ev_isr.S does that with
// interrupts on while it restores the registers, the C version below with them off.
void ev_compb(void)
{
    uint8_t ticked = 0;
    if ((int16_t)(ev_tick - ev_now()) <= 0) {
        ev_plan_tick();
        ev_tick += 2000;
        ticked = 1;
    }
    const uint16_t nx = ev_slow_axis(3, ev_slow_axis(2, ev_tick));
    cli();
    OCR1B = nx;
    sei();
    if (ticked && !producing) ev_produce();
}

#ifndef FTS_EVENT_ASM
ISR(TIMER1_COMPB_vect)
{
    TIMSK1 &= (uint8_t)~_BV(OCIE1B);
    sei();
    ev_compb();
    cli();
    TIMSK1 |= _BV(OCIE1B);
    if ((int16_t)(OCR1B - TCNT1) < EV_KICK) OCR1B = TCNT1 + EV_KICK;
}
#endif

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
#ifdef EV_STRESS
        // Test: what a firmware's other interrupts-off code does to the stepper. About every
        // 32nd pass blocks all interrupts for a pseudo-random time below EV_STRESS us.
        {
            static uint16_t lfsr = 0xACE1;
            lfsr = (uint16_t)(lfsr >> 1) ^ (uint16_t)(-(lfsr & 1) & 0xB400);
            if (!(lfsr & 0x1F)) {
                const uint16_t n = (uint16_t)(((uint32_t)(lfsr >> 5) * (uint16_t)(EV_STRESS * 4)) >> 11);
                cli();
                if (n) _delay_loop_2(n); // 4 cycles each
                sei();
            }
        }
#endif
        if (blk_idx >= TEST_NBLOCKS && !fts_busy()) PORTB |= 2; // all done
    }
}
