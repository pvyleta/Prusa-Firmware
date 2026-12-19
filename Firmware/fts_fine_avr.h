// Exact step times for X and Y on the AVR (build option FTS_FINE, see fts_core.h).
// Shared by the firmware (stepper.cpp) and the simavr harness (prototype/input_shaping/avr), so
// that the code measured there is the code that runs on the printer.
//
// Timer1 runs free at 2 MHz while the time-sliced path is active:
//   TIMER1_COMPC  DDA event every 125 counts (62.5 us), interrupts on (ISR_NOBLOCK). It works one
//                 slot ahead and queues the steps of X and Y with their exact timer value.
//   TIMER1_COMPA  makes the queued steps at their time (fts_fine_compa, assembler, short).
//   TIMER1_COMPB  tick boundary with the DDA event masked but interrupts on, then the producer.
// Steps of X and Y are pin toggles (TMC2130 double edge stepping): X on bit 0 and Y on bit 1 of
// port C, their direction pins on bit 0 and 1 of port L (Einsy RAMBo, and the harness).
//
// The includer defines FTS_FINE_DIR_XOR: bit a set when the direction pin of axis a is high for
// the positive direction.
#ifndef FTS_FINE_AVR_H
#define FTS_FINE_AVR_H
#include <avr/io.h>
#include <avr/interrupt.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// One queued step event. Layout is used by the assembler below: keep it at 4 bytes.
typedef struct {
    uint16_t t;     // timer value
    uint8_t  mn;    // bits 0..1: step pins to toggle (X 1, Y 2; both when they fall together),
                    // bits 4..7: number of steps (2 only now and then near 16 kHz)
    uint8_t  dir;   // direction pin levels of these axes (port L bits)
} fts_fine_ev_t;
#define FTS_FINE_Q 8                       // a power of 2; at most 4 are ever queued
#define FTS_FINE_QM 7                      // FTS_FINE_Q - 1, for the assembler
#define FTS_FINE_STR_(x) #x
#define FTS_FINE_STR(x) FTS_FINE_STR_(x)
extern fts_fine_ev_t fts_fine_q[FTS_FINE_Q];
extern volatile uint8_t fts_fine_head, fts_fine_tail;
extern uint16_t fts_fine_slot;             // nominal timer value of the DDA event that runs
extern uint8_t fts_fine_dn[2];             // steps on the grid (fast axis) for the next event
extern uint8_t fts_fine_ddir;              // their direction bits (fts_dda.dir)

// Closer than this to the step before (in timer counts), a step is waited for in the interrupt
// instead of a new one (entering and leaving costs about as much).
#define FTS_FINE_SPIN 10

#ifdef __cplusplus
}
#endif
#endif // FTS_FINE_AVR_H

#if defined(FTS_FINE_IMPLEMENTATION) && !defined(FTS_FINE_AVR_IMPL)
// in exactly one translation unit, after fts_core.h
#define FTS_FINE_AVR_IMPL
// named in the assembler: keep them under their names with LTO
__attribute__((used, externally_visible)) fts_fine_ev_t fts_fine_q[FTS_FINE_Q];
__attribute__((used, externally_visible)) volatile uint8_t fts_fine_head, fts_fine_tail;
uint16_t fts_fine_slot;
uint8_t fts_fine_dn[2];
uint8_t fts_fine_ddir;

// No writes to TIFR1 anywhere in this path: simavr (and so MK404) clears every flag of TIFR1 on
// such a write, not only those written as 1, and would lose the other compare matches. A stale
// OCF1A (the timer came round to an old OCR1A while the queue was empty) is caught in the ISR.
static inline __attribute__((always_inline)) void fts_fine_push(uint8_t off, uint8_t mn)
{
    const uint8_t h = fts_fine_head;
    fts_fine_ev_t *e = &fts_fine_q[h];
    const uint16_t t = fts_fine_slot + FTS_FINE_SLOT + off;
    e->t = t;
    e->mn = mn;
    e->dir = (fts_dda.dir ^ (FTS_FINE_DIR_XOR)) & mn & 3;
    cli();
    fts_fine_head = (h + 1) & (FTS_FINE_Q - 1);
    if (!(TIMSK1 & _BV(OCIE1A))) {
        OCR1A = t;
        TIMSK1 |= _BV(OCIE1A);
        if ((int16_t)(t - TCNT1) < 3) OCR1A = TCNT1 + 3; // due or late: as soon as possible
    }
    sei();
}

// In the DDA event, before fts_dda_event(): the grid steps of fast axes from the event before.
static inline __attribute__((always_inline)) void fts_fine_direct(void)
{
    uint8_t nx = fts_fine_dn[0], ny = fts_fine_dn[1];
    if (!(nx | ny)) return;
    fts_fine_dn[0] = fts_fine_dn[1] = 0;
    const uint8_t m = (nx ? 1 : 0) | (ny ? 2 : 0);
    const uint8_t d = (fts_fine_ddir ^ (FTS_FINE_DIR_XOR)) & m;
    cli(); // port L is shared with the timed steps
    PORTL = (PORTL & (uint8_t)~m) | d;
    for (;;) {
        uint8_t mm = 0;
        if (nx) { mm |= 1; --nx; }
        if (ny) { mm |= 2; --ny; }
        PINC = mm;
        if (!(nx | ny)) break;
        __builtin_avr_delay_cycles(16);
    }
    sei();
}

// The DDA event: grid steps of the event before, the event itself, then its timed steps in time
// order (X and Y within one timer count of each other go together). Returns 1 at the end of a
// tick, as fts_dda_event().
// (fo.off / fo.n are only read for the axes set in fo.mask / fo.dmask; with LTO gcc 7 cannot
// see that and warns)
static inline __attribute__((always_inline)) uint8_t fts_fine_event(void)
{
    fts_fine_direct();
    fts_fine_out_t fo;
    fo.mask = 0; fo.dmask = 0;
    const uint8_t end = fts_dda_event_fine(&fo);
    if (fo.dmask) {
        if (fo.dmask & 1) fts_fine_dn[0] = fo.n[0];
        if (fo.dmask & 2) fts_fine_dn[1] = fo.n[1];
        fts_fine_ddir = fts_dda.dir;
    }
    const uint8_t p = fo.mask;
    if (p == 1) fts_fine_push(fo.off[0], (uint8_t)(1 | (fo.n[0] << 4)));
    else if (p == 2) fts_fine_push(fo.off[1], (uint8_t)(2 | (fo.n[1] << 4)));
    else if (p == 3) {
        const uint8_t o0 = fo.off[0], o1 = fo.off[1];
        if (fo.n[0] == 1 && fo.n[1] == 1 && (uint8_t)(o0 - o1 + 1) <= 2) fts_fine_push(o0, 3 | (1 << 4));
        else if (o1 < o0) { fts_fine_push(o1, (uint8_t)(2 | (fo.n[1] << 4))); fts_fine_push(o0, (uint8_t)(1 | (fo.n[0] << 4))); }
        else { fts_fine_push(o0, (uint8_t)(1 | (fo.n[0] << 4))); fts_fine_push(o1, (uint8_t)(2 | (fo.n[1] << 4))); }
    }
    return end;
}

// Start of the DDA event (TIMER1_COMPC), interrupts still disabled: the event masks itself
// before it enables interrupts. Its compare can match again while it runs (after a resync put
// the compare just ahead of the timer while the interrupt was already pending), and a nested
// DDA event would corrupt the DDA state.
static inline __attribute__((always_inline)) void fts_fine_event_begin(void)
{
    TIMSK1 &= (uint8_t)~_BV(OCIE1C);
}

// End of the DDA event (TIMER1_COMPC): the next event 62.5 us after this one, or at the end of
// a tick the boundary (TIMER1_COMPB) right away, with the DDA event masked until it is done.
// Leaves interrupts disabled.
static inline __attribute__((always_inline)) void fts_fine_event_end(uint8_t end)
{
    const uint16_t next = fts_fine_slot + FTS_FINE_SLOT;
    cli();
    if (end) {
        OCR1B = TCNT1 + 8;
        TIMSK1 |= _BV(OCIE1B);
    } else {
        fts_fine_slot = next;
        OCR1C = next;
        if ((int16_t)(next - TCNT1) < 3) OCR1C = TCNT1 + 3; // late (held up): at once
        TIMSK1 |= _BV(OCIE1C);
    }
}

// After the tick boundary, interrupts disabled: the next DDA event, a tick later when idle.
static inline __attribute__((always_inline)) void fts_fine_event_next(uint8_t idle)
{
    const uint16_t next = fts_fine_slot + (idle ? FTS_TICK_COUNTS : FTS_FINE_SLOT);
    fts_fine_slot = next;
    OCR1C = next;
    if ((int16_t)(next - TCNT1) < 3) OCR1C = TCNT1 + 3;
    TIMSK1 |= _BV(OCIE1C);
}

// End of the producer (TIMER1_COMPB), right after its cli(): a timed step that fell due while a
// DDA event ran on top of the producer is made now. When the DDA event's return lands on that
// cli(), the step would otherwise wait for both interrupts-off tails, about 10 us.
static inline __attribute__((always_inline)) void fts_fine_take_due_step(void)
{
    if ((TIFR1 & _BV(OCF1A)) && (TIMSK1 & _BV(OCIE1A))) {
        sei();
        // the AVR runs one instruction after sei before an interrupt, simavr (and MK404) two
        __asm__ __volatile__("nop\n\tnop");
        cli();
    }
}

// The DDA event and the timed steps just ahead of the timer again: at the start, after the
// stepper interrupts were masked (st_isr_disable), or after interrupts were off for a long time.
// While the path runs on time it changes nothing (the planner asks for this after every block),
// so the slot grid does not move. Any state of the interrupt flag.
static inline void fts_fine_resync(void)
{
    const uint8_t sreg = SREG;
    cli();
    const uint16_t now = TCNT1;
    const uint8_t m = TIMSK1;
    if (m & _BV(OCIE1B)) {
        // the tick boundary is due: make sure its compare match is still ahead
        if ((uint16_t)(OCR1B - now) - 1u >= 16u) OCR1B = TCNT1 + 3;
    } else if (!(m & _BV(OCIE1C)) || (uint16_t)(fts_fine_slot - now) - 1u >= FTS_FINE_SLOT) {
        // stopped, or the next DDA event is not within one slot ahead: a fresh grid
        // (a masked boundary is not lost: the DDA event finds the tick used up and asks again)
        fts_fine_slot = now + 16;
        OCR1C = fts_fine_slot;
        TIMSK1 = m | _BV(OCIE1C);
    }
    if (fts_fine_head != fts_fine_tail) {
        // the timed step interrupt puts its compare back to the step time if it is not due
        OCR1A = TCNT1 + 3; // (read again: three counts are only 24 cycles)
        TIMSK1 |= _BV(OCIE1A);
    }
    SREG = sreg;
}

// No timed or grid step is waiting.
static inline uint8_t fts_fine_idle(void)
{
    return fts_fine_head == fts_fine_tail && !(fts_fine_dn[0] | fts_fine_dn[1]);
}

// Make every queued step now (quick stop / flush), so that the position stays exact.
// Call with interrupts disabled.
static inline void fts_fine_drain(void)
{
    uint8_t t = fts_fine_tail;
    while (t != fts_fine_head) {
        const fts_fine_ev_t *e = &fts_fine_q[t];
        const uint8_t m = e->mn & 3;
        PORTL = (PORTL & (uint8_t)~m) | e->dir;
        for (uint8_t n = e->mn >> 4; n; --n) { PINC = m; __builtin_avr_delay_cycles(16); }
        t = (t + 1) & (FTS_FINE_Q - 1);
    }
    fts_fine_tail = t;
    TIMSK1 &= (uint8_t)~_BV(OCIE1A);
    uint8_t nx = fts_fine_dn[0], ny = fts_fine_dn[1];
    if (nx | ny) {
        fts_fine_dn[0] = fts_fine_dn[1] = 0;
        const uint8_t m = (nx ? 1 : 0) | (ny ? 2 : 0);
        PORTL = (PORTL & (uint8_t)~m) | ((fts_fine_ddir ^ (FTS_FINE_DIR_XOR)) & m);
        while (nx | ny) {
            uint8_t mm = 0;
            if (nx) { mm |= 1; --nx; }
            if (ny) { mm |= 2; --ny; }
            PINC = mm;
            __builtin_avr_delay_cycles(16);
        }
    }
}

// ATmega2560 data addresses used below (checked against avr/io.h in fts_fine_check below)
// TCNT1L 0x84, TCNT1H 0x85, OCR1AL 0x88, OCR1AH 0x89, PORTL 0x10B, PINC (I/O) 0x06, TIMSK1 0x6F
#ifndef __cplusplus // the addresses are not constant expressions in C++; the C harness checks them
static inline void fts_fine_check(void)
{
    _Static_assert(FTS_FINE_Q - 1 == FTS_FINE_QM, "queue mask");
    _Static_assert(_SFR_MEM_ADDR(TCNT1L) == 0x84 && _SFR_MEM_ADDR(TCNT1H) == 0x85, "TCNT1");
    _Static_assert(_SFR_MEM_ADDR(OCR1AL) == 0x88 && _SFR_MEM_ADDR(OCR1AH) == 0x89, "OCR1A");
    _Static_assert(_SFR_MEM_ADDR(PORTL) == 0x10B && _SFR_IO_ADDR(PINC) == 0x06, "ports");
    _Static_assert(_SFR_MEM_ADDR(TIMSK1) == 0x6F && OCIE1A == 1 && sizeof(fts_fine_ev_t) == 4, "TIMSK1");
}
#endif

// TIMER1_COMPA: make the steps that are due. Written in assembler: it runs once per step of X
// and Y, so its entry and exit cost matter (about 60 cycles in all, 4 us).
// FTS_FINE_COMPA_ENTRY saves r24 and SREG; FTS_FINE_COMPA_BODY does the rest and returns.
// Registers: r22 queue index, r26:r27 step time, r24/r25/r23 scratch, Z entry pointer.
// r1 is not assumed to be zero.
#define FTS_FINE_COMPA_ENTRY \
    "push r24\n\t" \
    "in r24, __SREG__\n\t" \
    "push r24\n\t"
#define FTS_FINE_COMPA_BODY \
    "push r22\n\t" "push r23\n\t" "push r25\n\t" "push r26\n\t" "push r27\n\t" "push r30\n\t" "push r31\n\t" \
    "lds r22, fts_fine_tail\n\t" \
    "1:\n\t"                                   /* r22 = index of the event */ \
    "mov r30, r22\n\t" \
    "lsl r30\n\t" "lsl r30\n\t" \
    "ldi r31, 0\n\t" \
    "subi r30, lo8(-(fts_fine_q))\n\t" \
    "sbci r31, hi8(-(fts_fine_q))\n\t" \
    "ld r26, Z\n\t" "ldd r27, Z+1\n\t" \
    "2:\n\t"                                   /* wait until TCNT1 - t >= 0 */ \
    "lds r24, 0x84\n\t" "lds r25, 0x85\n\t"  /* TCNT1 */ \
    "sub r24, r26\n\t" "sbc r25, r27\n\t" \
    "brpl 3f\n\t" \
    "cpi r24, lo8(-" FTS_FINE_STR(FTS_FINE_SPIN) ")\n\t" \
    "ldi r23, hi8(-" FTS_FINE_STR(FTS_FINE_SPIN) ")\n\t" \
    "cpc r25, r23\n\t" \
    "brge 2b\n\t"                              /* close: wait for it here */ \
    "sts 0x89, r27\n\t" "sts 0x88, r26\n\t"  /* later: OCR1A, by compare match */ \
    "rjmp 5f\n\t" \
    "3:\n\t"                                   /* due: direction, then the step(s) */ \
    "ldd r25, Z+2\n\t" \
    "ldd r23, Z+3\n\t"                         /* direction bits (Z is free after this) */ \
    "mov r31, r25\n\t" "andi r31, 3\n\t"     /* r31 = step mask */ \
    "mov r30, r31\n\t" "com r30\n\t" \
    "lds r24, 0x10B\n\t"                       /* PORTL */ \
    "and r24, r30\n\t" \
    "or r24, r23\n\t" \
    "sts 0x10B, r24\n\t" \
    "swap r25\n\t" "andi r25, 15\n\t"        /* r25 = number of steps */ \
    "4:\n\t" \
    "out 0x06, r31\n\t"                        /* PINC: toggle = one step */ \
    "dec r25\n\t" \
    "breq 6f\n\t" \
    "ldi r24, 5\n\t" "7: dec r24\n\t" "brne 7b\n\t" /* 1 us between two steps of a burst */ \
    "rjmp 4b\n\t" \
    "6:\n\t"                                   /* next event */ \
    "inc r22\n\t" "andi r22, " FTS_FINE_STR(FTS_FINE_QM) "\n\t" \
    "lds r24, fts_fine_head\n\t" \
    "cp r22, r24\n\t" \
    "brne 1b\n\t" \
    "lds r24, 0x6F\n\t" "andi r24, 0xFD\n\t" "sts 0x6F, r24\n\t" /* queue empty: TIMSK1 &= ~OCIE1A */ \
    "5:\n\t" \
    "sts fts_fine_tail, r22\n\t" \
    "pop r31\n\t" "pop r30\n\t" "pop r27\n\t" "pop r26\n\t" "pop r25\n\t" "pop r23\n\t" "pop r22\n\t" \
    "pop r24\n\t" \
    "out __SREG__, r24\n\t" \
    "pop r24\n\t" \
    "reti\n\t"

// The vector on its own (the harness); the firmware shares it with the stock stepper.
#define FTS_FINE_COMPA_ISR() \
ISR(TIMER1_COMPA_vect, ISR_NAKED) \
{ \
    asm volatile(FTS_FINE_COMPA_ENTRY FTS_FINE_COMPA_BODY); \
}
#endif // FTS_FINE_IMPLEMENTATION
