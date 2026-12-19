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

#ifndef FTS_FINE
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
#ifdef TEST_PA_K
    fts_set_pa(TEST_PA_K); // pressure advance, K in 1/10000 s
#endif
#ifdef FTS_HC_GATE_TEST
    hc_gate_setup();
#endif
    TCCR1A = 0;
#ifdef FTS_FINE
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
