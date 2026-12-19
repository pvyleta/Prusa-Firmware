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
// Crash detection: the step interrupts latch the TMC2130 stall outputs (PK2 X, PK7 Y, low active;
// pulled up here) as in the firmware, so that their cost is in the measured CPU load. simrun
// pulls them low in a test (FTS_STALL, see ci/proto_tests.sh).
__attribute__((used)) volatile uint8_t stall_latch;
static inline __attribute__((always_inline)) void latch_stall(void)
{
    const uint8_t p = (uint8_t)~PINK & (_BV(2) | _BV(7)); // one read: 6 cycles when no stall
    if (p) stall_latch |= ((p & _BV(2)) ? 1 : 0) | ((p & _BV(7)) ? 2 : 0);
}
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
// Event-driven stepping: the firmware's own code (Firmware/fts_event_avr.h). Here the pins are
// bit k of port C (step) and port L (direction) for axis k, negative = high (as the harness's other builds).
#define EV_STEP_Z 2
#define EV_STEP_E 3
#define EV_DIR_Z 2
#define EV_DIR_E 3
#define EV_DIR_XOR 0x00
#define FTS_EVENT_HOLD() do {} while (0)
#define FTS_EVENT_RELEASE() do {} while (0)
#define FTS_EVENT_TICK_HOOK() do {} while (0)
#define FTS_EVENT_AFTER_PRODUCE() do {} while (0)
volatile uint8_t ev_idle_moving; // empty ticks while blocks were left (must stay 0)
#define FTS_EVENT_IDLE_TICK() do { if (blk_idx < TEST_NBLOCKS && fts_busy()) ++ev_idle_moving; } while (0) // (not the very first tick)
#define EV_STALL_X 2
#define EV_STALL_Y 7
#define EV_STALL_LATCH stall_latch
#define FTS_EVENT_IMPLEMENTATION
#include "fts_event_avr.h"
// what went wrong, for run_avr.sh EV_REPORT=1 (all 0 in a good run): empty ticks while blocks were
// left, ticks held back, time line shifts, X / Y steps over 20 us late (2 bytes)
volatile uint8_t ev_report[6];

#elif !defined(FTS_FINE)
// Step ISR: only the DDA fast path. Short, so nothing else needs to be polled from here.
ISR(TIMER1_COMPA_vect)
{
    latch_stall();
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
    latch_stall();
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
    fts_fine_take_due_step();
    producing = 0;
}
#endif //FTS_FINE

int main(void)
{
    DDRB = 0xFF; DDRC = 0xFF; DDRL = 0xFF;
    PORTK = _BV(2) | _BV(7); // stall outputs: pulled up (no stall)
    fts_init();
    fts_set_taps(test_taps);
#ifdef TEST_PA_K
    fts_set_pa(TEST_PA_K); // pressure advance, K in 1/10000 s
#endif
#ifdef FTS_HC_GATE_TEST
    hc_gate_setup();
#endif
    TCCR1A = 0;
#if defined(FTS_EVENT)
    TCCR1B = _BV(CS11); // free running, 2 MHz
    fts_ev_start();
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
#ifdef FTS_EVENT
        ev_report[0] = ev_idle_moving; ev_report[1] = fts_ev_stat[0]; ev_report[2] = fts_ev_stat[1];
        ev_report[3] = fts_ev_stat[2]; ev_report[4] = (uint8_t)fts_ev_late_steps; ev_report[5] = (uint8_t)(fts_ev_late_steps >> 8);
#endif
        if (blk_idx >= TEST_NBLOCKS && !fts_busy()) PORTB |= 2; // all done
    }
}
