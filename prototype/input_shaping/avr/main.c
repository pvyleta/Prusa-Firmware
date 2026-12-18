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
#include "../fts_core.h"

#define TEST_PROGMEM PROGMEM
#include BLOCKS_H

#include "taps.h" // generated: static const fts_taps_t test_taps[4]

volatile uint32_t spin;       // main loop counter: what the CPU has left for everything else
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
    if (negative) PORTL |= (uint8_t)(1 << axis); else PORTL &= (uint8_t)~(1 << axis);
}

// Step ISR: only the DDA fast path. Short, so nothing else needs to be polled from here.
ISR(TIMER1_COMPA_vect)
{
    PORTA |= 1;
    if (fts_dda_event()) TIMSK1 |= _BV(OCIE1B); // tick used up: run the boundary handler next
    PORTA &= (uint8_t)~1;
}

// Tick boundary + producer. The boundary part runs with interrupts off (a few microseconds),
// the producer with interrupts on so the step ISR preempts it.
ISR(TIMER1_COMPB_vect)
{
    TIMSK1 &= (uint8_t)~_BV(OCIE1B);
    PORTA |= 4;
    OCR1A = fts_tick_boundary() ? 1999 : 124;
    if (TCNT1 >= OCR1A) TCNT1 = OCR1A - 1; // late: do not let the timer run past the new TOP
    PORTA &= (uint8_t)~4;
    if (producing) return;
    producing = 1;
    sei();
    PORTA |= 2;
    while (fts_produce()) {}
    PORTA &= (uint8_t)~2;
    cli();
    producing = 0;
}

int main(void)
{
    DDRA = 0xFF; DDRB = 0xFF; DDRC = 0xFF; DDRL = 0xFF;
    fts_init();
    fts_set_taps(test_taps);
    // The same loop runs first without interrupts (calibration for the runner) and then with
    // the stepper active, so its slowdown is exactly the CPU time the stepper takes.
    uint8_t started = 0;
    for (;;) {
        spin++;
        if ((uint8_t)spin != 0) continue;
        if (!started) {
            if (spin < 16384) continue;
            started = 1;
            PORTB |= 1; // calibration done
            TCCR1A = 0;
            TCCR1B = _BV(WGM12) | _BV(CS11); // CTC, 2 MHz
            OCR1A = 1999; OCR1B = 20;
            TIMSK1 = _BV(OCIE1A);
            sei();
        } else if (blk_idx >= TEST_NBLOCKS && !fts_busy()) {
            PORTB |= 2; // all done
        }
    }
}
