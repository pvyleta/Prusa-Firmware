// Event-driven stepping for the time-sliced stepper (build option FTS_EVENT, experimental):
// every step of every axis at its exact time, no fixed-rate DDA ("interrupt to interrupt").
//
// Once per 1 ms tick, compare B turns the next segment into, per axis, n steps: the first t1
// after the tick start, then every dt (fts_event_boundary, fts_core.c). The tick is planned
// EV_AHEAD (1 ms) before it starts, into a small queue per axis. Timer1 runs free at 2 MHz.
//   X: compare A, Y: compare C. Hand-written interrupts below, one step per entry, about 5.5 us.
//   compare B: the tick boundary, Z steps (each at its time), E steps (a few at a time), the
//   producer. An E step between two tick boundaries takes a short assembler path
//   (FTS_EVENT_EFAST, about 7 us).
// Steps are pin toggles (TMC2130 double edge stepping). A tick has one direction per axis; the
// direction pin is set when the tick is taken from the queue, before its first step.
//
// Used by the firmware (stepper.cpp) and by the simulator harness (prototype/input_shaping),
// so that the harness runs this very code. The includer defines, before including it:
//   FTS_EVENT_IMPLEMENTATION       in one file: the data and the C part
//   FTS_EVENT_SHARED_COMPA         compare A is shared with the stock stepper interrupt: X
//                                  steps only while fts_mode is set, __vector_fts_stock else
//   EV_STEP_Z, EV_STEP_E           PINC bits of the Z and E step pins (X, Y: PC0, PC1)
//   EV_DIR_Z, EV_DIR_E             PORTL bits of the Z and E direction pins (X, Y: PL0, PL1)
//   EV_DIR_XOR                     PORTL bits that are high for a positive move
//   FTS_EVENT_HOLD() / _RELEASE()  hold off other interrupts during the tick boundary
//   FTS_EVENT_TICK_HOOK()          once per tick after the boundary, interrupts on
//   FTS_EVENT_AFTER_PRODUCE()      after the producer, interrupts off, compare B masked
//   FTS_EVENT_IDLE_TICK()          a tick with nothing to step (counting, tests)
//   EV_STALL_X, EV_STALL_Y,        optional: PINK bits of the X and Y stall outputs (low active),
//   EV_STALL_LATCH                 which each step of that axis ORs into this byte as 1 << axis
//   EV_ENDSTOPS                    optional (needs EV_STALL_*): moves that end at an end stop (homing, probing).
//                                  With it the includer also defines
//     EV_XY_ENDSTOP_HIT(axis)      X or Y (0, 1) stalled on two steps in a row while ev_arm_xy is set: records
//                                  it (interrupts off); the motors are stopped right after
//     EV_Z_ENDSTOP(neg)            before every Z step, interrupts off: true when Z has to stop (the includer
//                                  reads its pins and keeps the last sample). neg: the step goes down
//                                  Then, once per tick outside the producer (FTS_EVENT_TICK_HOOK), while
//                                  ev_stop is set: fts_ev_flush() and fts_flush(), as a quick stop does.
#ifndef FTS_EVENT_AVR_H
#define FTS_EVENT_AVR_H

#include "bglend.h"
#include <avr/io.h>
#include <avr/interrupt.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifdef FTS_HARMONICS
// with the harmonic compensation (M594): q, j and the step of j (+1, -1, or 0: evenly spaced),
// see fts_ev_out_t
typedef struct { __uint24 t, dt; uint8_t n, dir; uint16_t q; uint8_t j, jinc; } fts_evax_t; // 12 bytes
#define EV_ASM_SZ "12"
#define EV_ASM_HC "1"
#else
typedef struct { __uint24 t, dt; uint8_t n, dir; } fts_evax_t; // 8 bytes, see the assembler
#define EV_ASM_SZ "8"
#define EV_ASM_HC "0"
#endif
#define EV_Q 4                      // ticks queued per axis (power of 2)
#define EV_AHEAD FTS_TICK_COUNTS    // a tick is planned this long (timer counts) before it starts
#define EV_START 600                // the first tick after a rest starts this long after its plan is begun (300 us)
#define EV_KICK 4                   // a compare this many counts ahead of the timer still matches
#define EV_EZ_EARLY 200             // E steps up to this much early go out together (100 us)
#define EV_LATE 1000                // a tick boundary this late (0.5 ms) shifts the time line
#define EV_LATE_RESYNC 200          // after the step interrupts were masked: a step this late (100 us)
#define EV_Z_LEAD 40                // compare B comes this early for a Z step and waits for its time (20 us)
#define EV_Z_BND 240                // a Z step due this soon goes before the tick boundary's work (120 us)
#define EV_Z_DEFER 400              // the boundary waits for a Z step at most until this late (200 us)

extern fts_evax_t ev_act[4];        // the tick being stepped, per axis
extern fts_evax_t ev_q[4][EV_Q];    // ticks planned ahead, per axis
extern uint8_t ev_qh[4], ev_qt[4];
extern uint16_t ev_tick;            // timer count at which the next tick boundary is due
extern volatile uint8_t ev_producing, ev_in_b;
extern volatile uint8_t fts_ev_stat[4]; // [0] ticks held back (a queue full), [1] time line shifts, [2] of them at a resync
extern uint16_t fts_ev_late_steps;     // X / Y steps made more than EV_LATE_STEP late (interrupts were off)
extern uint16_t fts_ev_late_max[2];   // the latest a tick boundary [0] / a step at a resync [1] ran, timer counts
void ev_compb(uint8_t m5, uint8_t m2);
uint8_t fts_ev_idle(void);          // no step left anywhere in the queues
int16_t fts_ev_pending(uint8_t a);  // steps counted into the position but not made (interrupts off)
void fts_ev_flush(void);            // drop them, position back to the pins (interrupts off)
void fts_ev_start(void);            // fresh start, the timer runs free (interrupts off)
void fts_ev_resync(void);           // after the step interrupts were masked (interrupts off)
#ifdef EV_ENDSTOPS
void fts_ev_kick(void);             // a block waits and nothing moves: take it now, not at the next tick
// A move that ends at an end stop (FTS_HOMING). The step that sees it stops X, Y and Z at once, with
// interrupts off: the steps left in the ticks of X and Y are set aside (ev_cut), their interrupts and
// Z take nothing more, no tick is planned (ev_stop). E runs out what it has queued (a few steps at
// most; such moves do not extrude). What is dropped is counted back into the position at the next
// tick, by fts_ev_flush(), outside the producer.
extern volatile uint8_t ev_stop;    // stopped at an end stop: nothing is stepped or planned until fts_ev_flush()
extern uint8_t ev_arm_xy;           // the X and Y stall outputs are end stops now (enable_endstops)
extern uint8_t ev_pink[2];          // PINK as read before the last step of X / Y: a stop needs two stalls in a row
#endif

#ifdef __cplusplus
}
#endif

// ---- the assembler: X and Y step interrupts, the frame of compare B ----------------------------
// Fixed ATmega2560 addresses (data space): TCNT1 0x84/0x85, OCR1A 0x88/0x89, OCR1B 0x8A/0x8B,
// OCR1C 0x8C/0x8D, TIMSK1 0x6F, PORTL 0x10B, PINK 0x106. I/O space: PINC 0x06, RAMPZ 0x3B, SREG 0x3F.
//
// Per axis (ev_act[k]): byte 0 the fraction of t (1/256 count), 3-5 dt, 6 n steps left in this
// tick, 7 dir (PORTL bit). The timer count of t is the axis' compare register itself, which holds
// the time of the next step whenever n is not 0 (others write that register only while n is 0,
// with interrupts off). When n reaches 0 the next tick comes from the queue and its direction is
// set right then.
// The compare interrupt stays enabled: with n = 0 an entry takes the next tick from the queue,
// if there is one (the tick boundary queues every tick and, for an idle axis, sets the compare
// just ahead), and an entry before the step time (a stale match) changes nothing.
// The compare register is written first and the timer read after: with more than EV_SPIN counts
// to go at that read the match is still ahead for certain (a write also blocks a match in the
// following timer clock), anything closer is waited for here.
// Registers: r24 and SREG on the stack, r22, r23, r25 in GPIOR0-2 (I/O 0x1E, 0x2A, 0x2B: unused
// elsewhere in the firmware; X, Y and the compare B fast path never nest, as all run with interrupts
// off), Z in the refill. One step per entry: 82 cycles with the interrupt
// response (5.1 us; 3 of them count steps made over 20 us late), 8 more where compare A is
// shared with the stock interrupt, 4 more for the stall latch (EV_STALL_LATCH), 4 more with
// FTS_HARMONICS, and about 37 more (2.3 us) for a step the M594 table shifts (12 more again
// below 7.8 kHz, where q needs 16 bits).
#ifdef FTS_EVENT_SHARED_COMPA
#define EV_ASM_SHARED "1"
#else
#define EV_ASM_SHARED "0"
#endif
#define EV_STR_(x) #x
#define EV_STR(x) EV_STR_(x)
#ifdef EV_STALL_LATCH
#define EV_ASM_STALL "1"
#define EV_ASM_STALL_LATCH EV_STR(EV_STALL_LATCH)
#define EV_ASM_STALL_X EV_STR(EV_STALL_X)
#define EV_ASM_STALL_Y EV_STR(EV_STALL_Y)
#else
#define EV_ASM_STALL "0"
#define EV_ASM_STALL_LATCH "0"
#define EV_ASM_STALL_X "0"
#define EV_ASM_STALL_Y "0"
#endif
#ifdef EV_ENDSTOPS
#ifndef EV_STALL_LATCH
#error "EV_ENDSTOPS needs the stall outputs (EV_STALL_X, EV_STALL_Y, EV_STALL_LATCH)"
#endif
#define EV_ASM_ENDSTOP "1"
#else
#define EV_ASM_ENDSTOP "0"
#endif
#ifndef FTS_EVENT_EFAST
#define FTS_EVENT_EFAST 1           // E steps between tick boundaries in assembler (compare B fast path)
#endif
#define EV_ASM_EFAST EV_STR(FTS_EVENT_EFAST)
#ifdef FTS_EVENT_IMPLEMENTATION
__asm__(R"(
.equ EV_SPIN, 6
.equ EV_STALL, )" EV_ASM_STALL R"(
.equ EV_SZ, )" EV_ASM_SZ R"(
.equ EV_HC, )" EV_ASM_HC R"(
.equ EV_QN, )" EV_STR(EV_Q) R"(
.equ EV_KICKN, )" EV_STR(EV_KICK) R"(
.equ EV_EFAST, )" EV_ASM_EFAST R"(
.equ EV_EZ_EARLYN, )" EV_STR(EV_EZ_EARLY) R"(
.equ EV_BMARGIN, 63                  ; fast path only with the tick boundary 31.5 us ahead or more
.equ EV_STEPEN, )" EV_STR(EV_STEP_E) R"(
.equ EV_DIREN, )" EV_STR(EV_DIR_E) R"(
.equ EV_LATE_STEP, 40                ; 20 us: only when interrupts were off that long
.equ EV_ENDSTOP, )" EV_ASM_ENDSTOP R"(
.macro EVAXIS k, vect, ocrl, ocrh, shared, stall
    .section .text.\vect, "ax", @progbits
    .global \vect
\vect:
    push  r24
    in    r24, 0x3f
    push  r24
.if \shared
    lds   r24, fts_mode             ; compare A belongs to the stock interrupt unless set
    tst   r24
    brne  .Lown\k
    pop   r24
    out   0x3f, r24
    pop   r24
    jmp   __vector_fts_stock
.Lown\k:
.endif
    out   0x1e, r25                 ; GPIOR0-2 as save slots (1 cycle, push 2), see EV_GPIOR
    out   0x2a, r22
    out   0x2b, r23
    lds   r24, ev_act + EV_SZ * \k + 6
    tst   r24
    breq  .Lidle\k                  ; idle: a tick may have been queued since
    lds   r22, \ocrl                ; r23:r22 = step time (not through the timer's TEMP)
    lds   r23, \ocrh
    lds   r24, 0x84
    lds   r25, 0x85
    sub   r24, r22
    sbc   r25, r23                  ; now - step time
    brmi  .Learly\k
    sbiw  r24, EV_LATE_STEP          ; due (the usual entry): over 20 us late is counted
    brmi  .Lstep\k
    rjmp  .Lcount\k
.Lidle\k:
    rjmp  .Lnext\k                  ; (in reach of the branches here)
.if EV_STALL
.Lstall\k:
.if EV_ENDSTOP
    lds   r24, ev_pink + \k         ; what the step before read
    sts   ev_pink + \k, r25
    mov   r25, r24
.endif
    lds   r24, )" EV_ASM_STALL_LATCH R"(
    ori   r24, 1 << \k
    sts   )" EV_ASM_STALL_LATCH R"(, r24
.if EV_ENDSTOP
    ; An end stop (homing): the second stall in a row, as the stock interrupt asks for, while the end
    ; stops are checked. ev_hook_stall() stops the motors; this tick then ends with the step just made.
    sbrc  r25, \stall
    rjmp  .Lstalled\k
    lds   r24, ev_arm_xy
    tst   r24
    brne  1f
    rjmp  .Lstalled\k
1:  ldi   r24, \k
    call  ev_stall_call
.endif
    rjmp  .Lstalled\k
.endif
.Learly\k:
    adiw  r24, EV_SPIN
    brmi  .Lexit\k                  ; a stale match: the compare is at the step time already
.Lspin\k:
    lds   r24, 0x84
    lds   r25, 0x85
    sub   r24, r22
    sbc   r25, r23
    brmi  .Lspin\k
.Lstep\k:
.if EV_ENDSTOP
    ; The stall output is read right before the step and the step is still made, both as in the stock
    ; interrupt: homing stops at the very step it stops at there. (2 cycles before the edge, r25 is free.)
    lds   r25, 0x106
.endif
    ldi   r24, 1 << \k              ; the step edge (both edges step). Not sbi: simavr does
    out   0x06, r24                 ; that as read-modify-write and toggles other pins too
.if EV_STALL
.if EV_ENDSTOP
    sbrs  r25, \stall
    rjmp  .Lstall\k
    sts   ev_pink + \k, r25         ; no stall before this step
.else
    lds   r24, 0x106                ; PINK: this axis' stall output, low active, latched for
    sbrs  r24, \stall               ; crash detection (it looks once per tick)
    rjmp  .Lstall\k
.endif
.Lstalled\k:
.endif
    lds   r24, ev_act + EV_SZ * \k + 6
    dec   r24
    sts   ev_act + EV_SZ * \k + 6, r24
    breq  .Lidle\k                  ; tick done (its last t + dt is not needed)
.if EV_HC
    lds   r24, ev_act + EV_SZ * \k + 11
    tst   r24
    brne  .Lhcgo\k                  ; the steps of this tick are not evenly spaced
.endif
    lds   r24, ev_act + EV_SZ * \k + 0  ; t += dt
    lds   r25, ev_act + EV_SZ * \k + 3
    add   r24, r25
    sts   ev_act + EV_SZ * \k + 0, r24
    lds   r24, ev_act + EV_SZ * \k + 4
    adc   r22, r24
    lds   r24, ev_act + EV_SZ * \k + 5
    adc   r23, r24
.Lset\k:
    sts   \ocrh, r23                ; the compare at the next step, then look at the timer:
    sts   \ocrl, r22                ; more than EV_SPIN counts to go and the match is certain
    lds   r24, 0x84
    lds   r25, 0x85
    sub   r24, r22
    sbc   r25, r23
    adiw  r24, EV_SPIN
    brpl  .Lnear\k
.Lexit\k:
    in    r23, 0x2b
    in    r22, 0x2a
    in    r25, 0x1e
    pop   r24
    out   0x3f, r24
    pop   r24
    reti
.Lnear\k:
    sbiw  r24, EV_SPIN
    brpl  .Lstep\k                  ; due already
    rjmp  .Lspin\k
.if EV_HC
    ; Harmonic compensation: the next step comes dt - dd[j] q after this one (fts_ev_out_t), as
    ; dt + 32 q - (dd[j] + 32) q: the multiplication is unsigned, dd + 32 is 1..63. r24 = jinc:
    ; +1 or -1 (mod 32) in bits 0-4, bit 6 set when q > 255 (ev_queue). q < 256 (every step rate
    ; above 7.8 kHz, as q = g dt / 4096 with g <= 16) takes one 8 x 8 bit multiplication, P below
    ; 2^14 in r1:r0; else P (17 bits) in r25:r1:r0. fts_hc_dd is 32-byte aligned (fts_core.c):
    ; the address of row k, entry j is an ori, and no row crosses a 256-byte page.
.Lhcgo\k:
    push  r0
    push  r1
    push  r30
    push  r31
    bst   r24, 6                    ; q > 255
    lds   r30, ev_act + EV_SZ * \k + 10   ; j, and the next one
    add   r24, r30
    andi  r24, 31
    sts   ev_act + EV_SZ * \k + 10, r24
    ori   r30, lo8(fts_hc_dd + 32 * \k)
    ldi   r31, hi8(fts_hc_dd + 32 * \k)
    ld    r31, Z
    subi  r31, -32                  ; dd + 32
    lds   r24, ev_act + EV_SZ * \k + 8    ; q
    brts  .Lhcw\k
    mul   r31, r24
    lds   r24, ev_act + EV_SZ * \k + 0    ; t -= P
    sub   r24, r0
    sbc   r22, r1
    sbci  r23, 0
.Lhcdt\k:
    lds   r25, ev_act + EV_SZ * \k + 3    ; t += dt (which holds dt + 32 q)
    add   r24, r25
    sts   ev_act + EV_SZ * \k + 0, r24
    lds   r24, ev_act + EV_SZ * \k + 4
    adc   r22, r24
    lds   r24, ev_act + EV_SZ * \k + 5
    adc   r23, r24
    pop   r31
    pop   r30
    pop   r1
    pop   r0
    rjmp  .Lset\k
.Lhcw\k:
    lds   r25, ev_act + EV_SZ * \k + 9
    mul   r31, r25
    mov   r30, r0
    mov   r25, r1
    mul   r31, r24
    add   r1, r30
    clr   r30                       ; (leaves the carry)
    adc   r25, r30
    lds   r24, ev_act + EV_SZ * \k + 0    ; t -= P
    sub   r24, r0
    sbc   r22, r1
    sbc   r23, r25
    rjmp  .Lhcdt\k
.endif
    ; the next tick from the queue, if there is one
.Lnext\k:
.if EV_ENDSTOP
    lds   r24, ev_stop              ; stopped at an end stop: what is queued will be dropped
    tst   r24
    breq  3f
    rjmp  .Lexit\k
3:
.endif
    lds   r24, ev_qt + \k
    lds   r25, ev_qh + \k
    cp    r24, r25
    brne  2f
    rjmp  .Lexit\k                  ; none: wait for the tick boundary (out of branch reach)
2:
    push  r30
    push  r31
    mov   r30, r24
.if EV_HC
    lsl   r30                       ; qt * 12
    add   r30, r24
    lsl   r30
    lsl   r30
.else
    lsl   r30                       ; qt * 8
    lsl   r30
    lsl   r30
.endif
    clr   r31
    subi  r30, lo8(-(ev_q + EV_SZ * EV_QN * \k))
    sbci  r31, hi8(-(ev_q + EV_SZ * EV_QN * \k))
    inc   r24
    andi  r24, EV_QN - 1
    sts   ev_qt + \k, r24
    ld    r24, Z+
    sts   ev_act + EV_SZ * \k + 0, r24
    ld    r22, Z+                   ; t: to the compare register, at .Lset
    ld    r23, Z+
    ld    r24, Z+
    sts   ev_act + EV_SZ * \k + 3, r24
    ld    r24, Z+
    sts   ev_act + EV_SZ * \k + 4, r24
    ld    r24, Z+
    sts   ev_act + EV_SZ * \k + 5, r24
    ld    r24, Z+
    sts   ev_act + EV_SZ * \k + 6, r24
.if EV_HC
    ld    r25, Z+
    ld    r24, Z+
    sts   ev_act + EV_SZ * \k + 8, r24
    ld    r24, Z+
    sts   ev_act + EV_SZ * \k + 9, r24
    ld    r24, Z+
    sts   ev_act + EV_SZ * \k + 10, r24
    ld    r24, Z
    sts   ev_act + EV_SZ * \k + 11, r24
.else
    ld    r25, Z
.endif
    sts   ev_act + EV_SZ * \k + 7, r25 ; (fts_ev_pending reads it)
    pop   r31
    pop   r30
    lds   r24, 0x10b                ; direction of the new tick, before its first step
    eor   r25, r24
    andi  r25, 1 << \k
    eor   r24, r25
    sts   0x10b, r24
.if EV_ENDSTOP
    tst   r25                       ; the other way now: the two stalls in a row start anew (the stock
    breq  4f                        ; interrupt keeps a sample per direction)
    ldi   r24, 0xff
    sts   ev_pink + \k, r24
4:
.endif
    rjmp  .Lset\k
.Lcount\k:
    lds   r24, fts_ev_late_steps     ; up to 65535
    lds   r25, fts_ev_late_steps + 1
    adiw  r24, 1
    breq  1f
    sts   fts_ev_late_steps + 1, r25
    sts   fts_ev_late_steps, r24
1:  rjmp  .Lstep\k
.endm

.if EV_ENDSTOP
; ev_hook_stall(axis in r24) from the X / Y step interrupts: saves what a C function may change and
; the interrupt still needs (r22, r23: the step time; r24 and r25 are free there). 13 bytes of stack,
; 6 for the two return addresses, and the function's own.
    .section .text.ev_stall_call, "ax", @progbits
ev_stall_call:
    push  r0
    push  r1
    clr   r1
    in    r0, 0x3b
    push  r0
    push  r18
    push  r19
    push  r20
    push  r21
    push  r22
    push  r23
    push  r26
    push  r27
    push  r30
    push  r31
    call  ev_hook_stall
    pop   r31
    pop   r30
    pop   r27
    pop   r26
    pop   r23
    pop   r22
    pop   r21
    pop   r20
    pop   r19
    pop   r18
    pop   r0
    out   0x3b, r0
    pop   r1
    pop   r0
    ret
.endif

EVAXIS 0, __vector_17, 0x88, 0x89, )" EV_ASM_SHARED R"(, )" EV_ASM_STALL_X R"(
EVAXIS 1, __vector_19, 0x8c, 0x8d, 0, )" EV_ASM_STALL_Y R"(

; Compare B (tick boundary, Z and E steps, producer): the frame around ev_compb(). Compare B is
; masked at once, and with it the two long interrupts that run with interrupts on: the temperature
; manager (Timer5 A, about 1.4 ms) and the soft PWM (Timer2 B). Whenever one of them could start
; while compare B is masked, it would hold up the next tick by its whole length: the motion then
; pauses (ev_shift), which is heard as a click. They are let in together with compare B only: in
; the producer and at the return. Their masks are kept on the stack, as a nested compare B may have
; interrupted the temperature manager, which has switched itself off. Then everything runs with interrupts on, the saving and restoring of the
; registers too. It is let in again only in the last instructions before reti, with interrupts
; off: so it never nests on a frame that is about to be dropped, and X and Y steps wait about
; 3.3 us for this at most. If its compare time has passed while it was masked, the compare is
; set just ahead (real hardware would keep the flag and come back at once anyway; simavr drops
; a flag raised while masked).
    .section .text.__vector_18, "ax", @progbits
.if EV_EFAST
.Lbfull:                            ; (before the entry: in reach of the branches)
    in    r23, 0x2b
    in    r22, 0x2a
    in    r25, 0x1e
    rjmp  .Lbslow
.endif
    .global __vector_18
__vector_18:
    push  r24
    in    r24, 0x3f
    push  r24
.if EV_EFAST
    ; Fast path for E steps between two tick boundaries (Z idle, the next tick boundary more than
    ; EV_BMARGIN away, no X / Y step waiting): the E step that is due and the next compare, with
    ; interrupts off, as in the X / Y interrupts. About 7 us instead of a whole entry (the frame with all registers and
    ; ev_compb with interrupts on, about 16 us). The full path below does everything else: the
    ; tick boundary, Z, and E steps closer together than EV_EZ_EARLY (a fast E move, batched).
    ; After any full entry an idle axis (n = 0) has nothing queued (ev_slow_axis takes a queued
    ; tick at once, after ev_plan_tick), and only a full entry queues: so Z with n = 0 is idle.
    out   0x1e, r25                 ; GPIOR0-2 as in the X / Y interrupts (interrupts stay off)
    out   0x2a, r22
    out   0x2b, r23
    in    r24, 0x16                 ; TIFR1: an X or Y step waiting (compare B outranks C only by
    andi  r24, 0x0a                 ; vector order): the full path, which lets it in after about
    brne  .Lbfull                   ; 2 us, rather than 7 us here
    lds   r24, ev_act + EV_SZ * 2 + 6
    tst   r24
    brne  .Lbfull                   ; Z is stepping
    lds   r22, 0x84                 ; r23:r22 = now
    lds   r23, 0x85
    lds   r24, ev_tick
    lds   r25, ev_tick + 1
    sub   r24, r22
    sbc   r25, r23
    sbiw  r24, EV_BMARGIN
    brmi  .Lbfull                   ; the tick boundary is due, or nearly
    lds   r24, ev_act + EV_SZ * 3 + 6
    tst   r24
    breq  .Lbfull                   ; E idle (an entry for the tick or a stale one)
    lds   r24, ev_act + EV_SZ * 3 + 1 ; E's step time against now, as ev_slow_axis
    lds   r25, ev_act + EV_SZ * 3 + 2
    sub   r24, r22
    sbc   r25, r23
    subi  r24, lo8(EV_EZ_EARLYN + 1)
    sbci  r25, hi8(EV_EZ_EARLYN + 1)
    brpl  .Lbewait                  ; not due (a stale match)
    ldi   r24, 1 << EV_STEPEN
    out   0x06, r24                 ; the step (PINC toggle)
    lds   r24, ev_act + EV_SZ * 3 + 6
    dec   r24
    sts   ev_act + EV_SZ * 3 + 6, r24
    breq  .Lbetick                  ; E's tick is done
    lds   r24, ev_act + EV_SZ * 3 + 0 ; t += dt
    lds   r25, ev_act + EV_SZ * 3 + 3
    add   r24, r25
    sts   ev_act + EV_SZ * 3 + 0, r24
    lds   r24, ev_act + EV_SZ * 3 + 1
    lds   r25, ev_act + EV_SZ * 3 + 4
    adc   r24, r25
    sts   ev_act + EV_SZ * 3 + 1, r24
    lds   r24, ev_act + EV_SZ * 3 + 2
    lds   r25, ev_act + EV_SZ * 3 + 5
    adc   r24, r25
    sts   ev_act + EV_SZ * 3 + 2, r24
    lds   r24, ev_act + EV_SZ * 3 + 1 ; the next step due within EV_EZ_EARLY (a fast E move,
    lds   r25, ev_act + EV_SZ * 3 + 2 ; or this entry was late): the full path, which batches
    sub   r22, r24
    sbc   r23, r25                  ; now - t
    subi  r22, lo8(-EV_EZ_EARLYN)
    sbci  r23, hi8(-EV_EZ_EARLYN)
    brpl  .Lbfull2
.Lbeset0:                           ; r25:r24 = E's next step time
    lds   r22, ev_tick              ; the next compare: E's step or the tick, the earlier
    lds   r23, ev_tick + 1
    cp    r24, r22
    cpc   r25, r23
    brmi  .Lbeset
.Lbetick:                           ; (the next tick of E starts at the tick boundary or later)
    lds   r24, ev_tick
    lds   r25, ev_tick + 1
.Lbeset:                            ; both are far enough ahead (EV_BMARGIN, EV_EZ_EARLY)
    sts   0x8b, r25
    sts   0x8a, r24
    in    r23, 0x2b
    in    r22, 0x2a
    in    r25, 0x1e
    pop   r24
    out   0x3f, r24
    pop   r24
    reti
.Lbewait:                           ; a stale match: only the compare
    lds   r24, ev_act + EV_SZ * 3 + 1
    lds   r25, ev_act + EV_SZ * 3 + 2
    rjmp  .Lbeset0
.Lbfull2:
    rjmp  .Lbfull
.Lbslow:
.endif
    lds   r24, 0x6f
    andi  r24, 0xfb                 ; ~(1 << OCIE1B)
    sts   0x6f, r24
    lds   r24, 0x73
    push  r24
    andi  r24, 0xfd                 ; ~(1 << OCIE5A)
    sts   0x73, r24
    lds   r24, 0x70
    push  r24
    andi  r24, 0xfb                 ; ~(1 << OCIE2B)
    sts   0x70, r24
    sei
    push  r25
    push  r18
    push  r19
    push  r0
    push  r1
    clr   r1
    in    r0, 0x3b
    push  r0
    push  r20
    push  r21
    push  r22
    push  r23
    push  r26
    push  r27
    push  r30
    push  r31
    in    r30, 0x3d
    in    r31, 0x3e
    ldd   r24, Z+16                 ; TIMSK5 and TIMSK2 as they were, below the 14 registers
    ldd   r22, Z+15
    call  ev_compb
    pop   r31
    pop   r30
    pop   r27
    pop   r26
    pop   r23
    pop   r22
    pop   r21
    pop   r20
    pop   r0
    out   0x3b, r0
    pop   r1
    pop   r0
    cli
    lds   r24, ev_compb_on          ; not when the stock interrupt took over meanwhile
    tst   r24
    breq  1f
    lds   r24, 0x6f
    ori   r24, 0x04                 ; 1 << OCIE1B
    sts   0x6f, r24
    lds   r24, 0x8a
    lds   r25, 0x8b
    lds   r18, 0x84
    lds   r19, 0x85
    sub   r24, r18
    sbc   r25, r19
    sbiw  r24, EV_KICKN
    brpl  1f
    subi  r18, lo8(-EV_KICKN)
    sbci  r19, hi8(-EV_KICKN)
    sts   0x8b, r19
    sts   0x8a, r18
1:  pop   r19
    pop   r18
    pop   r25
    pop   r24
    sts   0x70, r24
    pop   r24
    sts   0x73, r24
    pop   r24
    out   0x3f, r24
    pop   r24
    reti
)");
#endif

#ifdef FTS_EVENT_IMPLEMENTATION

#ifdef __cplusplus
extern "C" {
#endif
// used by the assembler
BG_LEND __attribute__((used)) fts_evax_t ev_act[4];
BG_LEND __attribute__((used)) fts_evax_t ev_q[4][EV_Q];
__attribute__((used)) uint8_t ev_qh[4], ev_qt[4];
__attribute__((used)) uint16_t fts_ev_late_steps;
__attribute__((used)) volatile uint8_t ev_compb_on; // compare B is ours (fts_mode)
__attribute__((used)) uint16_t ev_tick; // (the compare B fast path reads it)
volatile uint8_t ev_producing, ev_in_b;
volatile uint8_t fts_ev_stat[4];
uint16_t fts_ev_late_max[2];
#ifdef EV_ENDSTOPS
__attribute__((used)) volatile uint8_t ev_stop;
__attribute__((used)) uint8_t ev_arm_xy;
__attribute__((used)) uint8_t ev_pink[2] = { 0xff, 0xff };
static uint8_t ev_cut[2];           // X, Y: steps of the tick in ev_act that the stop left out
#endif

#define EV_INLINE static inline __attribute__((always_inline))
#define EV_NOINLINE __attribute__((noinline))

// PORTL bit of each axis' direction pin
EV_INLINE uint8_t ev_dirbit(uint8_t a)
{
    return a == 0 ? 1 : a == 1 ? 2 : a == 2 ? (uint8_t)(1 << EV_DIR_Z) : (uint8_t)(1 << EV_DIR_E);
}

// The timer, read where interrupts are on. The step interrupts use the 16 bit timer registers
// too, and those share one temporary high byte: an interrupt between the two halves of a read
// here would give this read the wrong high byte (256 counts ahead).
EV_INLINE uint16_t ev_now(void) { cli(); const uint16_t t = TCNT1; sei(); return t; }

#ifdef EV_ENDSTOPS
// Stops X and Y where they are and lets nothing new start (see ev_stop). Interrupts off. in_isr: the
// axis whose step interrupt this is called from, after its step and before that step is counted off
// (it goes on to count it, and that step is the last one); any other value from elsewhere.
static void ev_halt(uint8_t in_isr)
{
    if (ev_stop) return;
    ev_stop = 1;
    for (uint8_t a = 0; a < 2; ++a) {
        const uint8_t n = ev_act[a].n;
        if (a == in_isr) { ev_cut[a] = (uint8_t)(n - 1); ev_act[a].n = 1; }
        else { ev_cut[a] = n; ev_act[a].n = 0; }
    }
}

// from the X / Y step interrupts (ev_stall_call), interrupts off
__attribute__((used)) void ev_hook_stall(uint8_t a)
{
    if (ev_stop) return;
    EV_XY_ENDSTOP_HIT(a);
    ev_halt(a);
}
#endif

// Z or E (they belong to compare B alone, which is masked while it runs): makes the steps that
// are due within EV_EZ_EARLY, a few at a time (a fast E move, e.g. a filament unload at about
// 33 kHz, would otherwise cost one compare B interrupt per step). Returns the time of the next
// one, or t_max if that is earlier.
EV_INLINE uint16_t ev_slow_axis(uint8_t a, uint8_t stepbit, uint16_t t_max)
{
    fts_evax_t *e = &ev_act[a];
    const uint8_t bit = ev_dirbit(a);
    for (;;) {
        if (!e->n) {
            const uint8_t qt = ev_qt[a];
            if (qt == ev_qh[a]) return t_max;
            // the fields E uses, one by one (a struct copy is a loop of 12 bytes, twice as long)
            const fts_evax_t *q = &ev_q[a][qt];
            e->t = q->t; e->dt = q->dt; e->n = q->n; e->dir = q->dir;
            ev_qt[a] = (qt + 1) & (EV_Q - 1);
            cli();                  // the step interrupts write this port too
            PORTL = (PORTL & (uint8_t)~bit) | (e->dir & bit); // its first step is still ahead
            sei();
        }
        const uint16_t t = (uint16_t)(e->t >> 8);
        if ((int16_t)(t - ev_now()) > EV_EZ_EARLY) return (int16_t)(t - t_max) < 0 ? t : t_max;
        cli();
        PINC = stepbit;
        e->t += e->dt;
        --e->n;
        sei();
    }
}

// Z (compare B, masked while it runs): every step at its own time, as X and Y, not batched
// (issue 69: the motor tone of Z, M594 Z). Steps due within `ahead` counts are waited for and
// made, with interrupts on (X and Y steps go on meanwhile); returns the time compare B should
// come for the next one (EV_Z_LEAD before it), or t_max if that is earlier.
static EV_NOINLINE uint16_t ev_z_axis(uint16_t t_max, int16_t ahead)
{
    fts_evax_t *e = &ev_act[2];
    const uint8_t bit = ev_dirbit(2);
    for (;;) {
#ifdef EV_ENDSTOPS
        if (ev_stop) return t_max;  // what is left stays where it is: fts_ev_flush() counts it back
#endif
        if (!e->n) {
            const uint8_t qt = ev_qt[2];
            if (qt == ev_qh[2]) return t_max;
            *e = ev_q[2][qt];
            ev_qt[2] = (qt + 1) & (EV_Q - 1);
            cli();                  // the step interrupts write this port too
            PORTL = (PORTL & (uint8_t)~bit) | (e->dir & bit); // its first step is still ahead
            sei();
        }
        const uint16_t t = (uint16_t)(e->t >> 8);
        if ((int16_t)(t - ev_now()) > ahead) {
            const uint16_t c = t - EV_Z_LEAD;
            return (int16_t)(c - t_max) < 0 ? c : t_max;
        }
        while ((int16_t)(t - ev_now()) > 0) {}
        cli();
#ifdef EV_ENDSTOPS
        // The PINDA and Z's stall output are read right before the step, and the step is still made, both
        // as in the stock interrupt: Z stops at the very step it stops at there.
        const uint8_t hit = EV_Z_ENDSTOP((e->dir & bit) != ((uint8_t)(EV_DIR_XOR) & bit));
#endif
        PINC = (uint8_t)(1 << EV_STEP_Z);
#ifdef FTS_HARMONICS
        if (e->jinc) {
            // as the X / Y interrupts: the next step dt - (dd[j] + 32) q later, dt holding dt + 32 q
            const uint8_t j = e->j;
            e->j = (uint8_t)(j + e->jinc) & 31;
            e->t += e->dt - (__uint24)((uint8_t)(fts_hc_dd[2][j] + 32)) * (__uint24)e->q;
        } else
#endif
            e->t += e->dt;
        --e->n;
#ifdef EV_ENDSTOPS
        if (hit) { ev_halt(0xff); sei(); return t_max; }
#endif
        sei();
    }
}

// one axis' part of a tick into its queue; returns the new queue head
EV_INLINE uint8_t ev_queue(uint8_t a, const fts_ev_out_t *o, uint16_t t0)
{
    const uint8_t h = ev_qh[a];
    if (!o->n[a]) return h;
    fts_evax_t *e = &ev_q[a][h];
    e->t = ((__uint24)t0 << 8) + (__uint24)o->t1[a];
    e->dt = (__uint24)o->dt[a]; e->n = o->n[a];
#ifdef FTS_HARMONICS
    // jinc: the step of j (mod 32), bit 6 set where q needs 16 bits (the X / Y interrupts)
    if (a < FTS_HC_AXES && o->q[a]) { e->q = o->q[a]; e->j = o->j[a]; e->jinc = (uint8_t)(((o->dir & (1 << a)) ? 31 : 1) | (o->q[a] > 255 ? 0x40 : 0)); }
    else e->jinc = 0;
#endif
    const uint8_t bit = ev_dirbit(a);
    // the pin level: EV_DIR_XOR for a positive move, the other one for a negative move
    e->dir = (uint8_t)((o->dir & (1 << a)) ? ~(EV_DIR_XOR) : (EV_DIR_XOR)) & bit;
    return (h + 1) & (EV_Q - 1);
}

EV_INLINE uint8_t ev_full(uint8_t a) { return (uint8_t)((ev_qh[a] + 1) & (EV_Q - 1)) == ev_qt[a]; }

// Everything that has a time moves later by d counts: the steps of the tick being made, the
// queued ticks, the next tick boundary. A late tick boundary or the step interrupts being masked
// for a while delay the motion as a whole; the steps keep their spacing (no burst to catch up).
// Interrupts off.
static void ev_shift(uint16_t d)
{
    const __uint24 d8 = (__uint24)d << 8;
    if (ev_act[0].n) OCR1A += d;
    if (ev_act[1].n) OCR1C += d;
    ev_act[2].t += d8; ev_act[3].t += d8;
    for (uint8_t a = 0; a < 4; ++a)
        for (uint8_t i = 0; i < EV_Q; ++i) ev_q[a][i].t += d8;
    ev_tick += d;
    ++fts_ev_stat[1];
}

// The tick that starts EV_AHEAD from now, into each axis' queue. Written with interrupts on
// (the step interrupts read only the entries before the queue head), handed over by moving the
// heads with them off. An idle X or Y gets its compare just ahead: its interrupt then takes the
// tick from the queue.
static EV_NOINLINE void ev_plan_tick(void)
{
    // room for one more tick on every axis, or plan nothing now: the motion waits a tick
    // (late, never lost)
    if (ev_full(0) || ev_full(1) || ev_full(2) || ev_full(3)) { ++fts_ev_stat[0]; return; }
#ifdef EV_ENDSTOPS
    if (ev_stop) return;            // stopped at an end stop: the segments wait for fts_flush()
#endif
    const uint16_t t0 = ev_tick + EV_AHEAD;
    fts_ev_out_t o;
    const uint8_t idle = fts_event_boundary(&o);
    if (idle) { FTS_EVENT_IDLE_TICK(); return; }
    const uint8_t h0 = ev_queue(0, &o, t0), h1 = ev_queue(1, &o, t0);
    ev_qh[2] = ev_queue(2, &o, t0); // Z and E: read by compare B only
    ev_qh[3] = ev_queue(3, &o, t0);
    cli();
    ev_qh[0] = h0; ev_qh[1] = h1;
    if (o.n[0] && !ev_act[0].n) OCR1A = TCNT1 + EV_KICK;
    if (o.n[1] && !ev_act[1].n) OCR1C = TCNT1 + EV_KICK;
    sei();
}

// Lets compare B, the temperature manager and the soft PWM in while the producer runs.
EV_INLINE void ev_let_in(uint8_t m5, uint8_t m2)
{
    cli();
    if (ev_compb_on) {
        TIMSK1 |= _BV(OCIE1B);
        if ((int16_t)(OCR1B - TCNT1) < EV_KICK) OCR1B = TCNT1 + EV_KICK;
    }
    TIMSK5 = m5; TIMSK2 = m2;
    sei();
}

// and holds them off again
#define EV_HOLD_OFF(m5, m2) do { \
    TIMSK1 &= (uint8_t)~_BV(OCIE1B); \
    TIMSK5 = (m5) & (uint8_t)~_BV(OCIE5A); TIMSK2 = (m2) & (uint8_t)~_BV(OCIE2B); \
} while (0)

// The producer, below everything else: compare B is let in again meanwhile (the next tick
// boundaries, Z and E steps), and masked again before this returns.
static EV_NOINLINE void ev_produce(uint8_t m5, uint8_t m2)
{
    ev_producing = 1;
#ifdef EV_ENDSTOPS
    // A start from rest (homing and probing: hundreds of them in a G80): the first tick is planned
    // right here, as soon as it is produced, to start EV_START later, not at the next tick boundary and
    // then EV_AHEAD later. The time line moves with it: the next boundary is due when this tick starts.
    // The others are held off only while it is planned, as at every tick boundary. (A boundary that came
    // between may have planned it already: then the time line stays.)
    uint8_t rest = !fts_busy() && fts_ev_idle();
    ev_let_in(m5, m2);
    while (fts_produce()) {
        if (!rest) continue;
        rest = 0;
        cli();
        if (!fts_ev_idle()) { sei(); continue; }
        EV_HOLD_OFF(m5, m2);
        FTS_EVENT_HOLD();           // no power panic between the position and the queues
        ev_tick = TCNT1 + (uint16_t)(EV_START - EV_AHEAD);
        sei();
        ev_plan_tick();
        ev_tick += FTS_TICK_COUNTS;
        cli();
        OCR1B = ev_tick;
        FTS_EVENT_RELEASE();
        ev_let_in(m5, m2);
    }
#else
    ev_let_in(m5, m2);
    while (fts_produce()) {}
#endif
    cli();
    EV_HOLD_OFF(m5, m2);
    ev_producing = 0;
    FTS_EVENT_AFTER_PRODUCE();
    sei();
}

// Compare B: the tick boundary (1 ms), Z and E steps, then the producer. Called with interrupts
// on and compare B masked, and returns like that: X and Y steps are not held up. The frame
// (assembler) lets compare B in again only together with its return from the interrupt. Nesting
// is bounded at three: a crash stop from the hook switches compare B on again (st_isr_enable), so
// one full nested compare B can run under it, and inside that one's producer a third that only
// does the tick part (ev_producing is set).
// m5, m2: TIMSK5 and TIMSK2 before the frame masked the temperature manager and the soft PWM.
__attribute__((used)) void ev_compb(uint8_t m5, uint8_t m2)
{
    uint8_t ticked = 0;
    ev_in_b = 1;
    {
        cli();
        FTS_EVENT_HOLD();
        sei();
        int16_t late = (int16_t)(ev_now() - ev_tick);
        uint16_t tb = ev_tick;      // compare B comes back for the boundary by then
        // A Z step due while the boundary would run goes first: the boundary waits for it, right
        // after it (its ticks are planned 1 ms ahead), within EV_Z_DEFER.
#ifdef EV_ENDSTOPS
        if (late >= 0 && late < EV_Z_DEFER && ev_act[2].n && !ev_stop) { // (a stopped Z keeps its tick)
#else
        if (late >= 0 && late < EV_Z_DEFER && ev_act[2].n) {
#endif
            const uint16_t tz = (uint16_t)(ev_act[2].t >> 8);
            if ((int16_t)(tz - ev_now()) <= EV_Z_BND) { late = -1; tb = tz + 1; }
        }
        if (late >= 0) {
            if ((uint16_t)late > fts_ev_late_max[0]) fts_ev_late_max[0] = (uint16_t)late;
            if (late > EV_LATE) { cli(); ev_shift((uint16_t)late); sei(); }
            ev_plan_tick();
            ev_tick += FTS_TICK_COUNTS;
            ticked = 1;
        }
        // (Z idle, its usual state: no call)
        const uint16_t tz = (ev_act[2].n || ev_qt[2] != ev_qh[2]) ? ev_z_axis(tb, EV_Z_LEAD) : tb;
        const uint16_t nx = ev_slow_axis(3, (uint8_t)(1 << EV_STEP_E), tz);
        cli();
        OCR1B = nx;
        // Before power panic is let in again: a stop from it (it never returns here) must be able
        // to switch compare B on again (st_isr_enable), or its retract would never be produced.
        // A nested compare B from here on is the same as one inside the producer.
        ev_in_b = 0;
        FTS_EVENT_RELEASE();
        sei();
    }
    // crash detection may stop the print (quickStop): never while the producer is half-way
    // through a segment (this is then a nested compare B inside it)
    if (ticked && !ev_producing) FTS_EVENT_TICK_HOOK();
    if (ticked && !ev_producing) ev_produce(m5, m2);
}

uint8_t fts_ev_idle(void)
{
    for (uint8_t a = 0; a < 4; ++a) if (ev_act[a].n || ev_qh[a] != ev_qt[a]) return 0;
    return 1;
}

int16_t fts_ev_pending(uint8_t a)
{
    const uint8_t bit = ev_dirbit(a), pos = (uint8_t)(EV_DIR_XOR) & bit;
    int16_t p = 0;
    const fts_evax_t *e = &ev_act[a];
    uint8_t n = e->n;
#ifdef EV_ENDSTOPS
    if (a < 2) n += ev_cut[a];      // what a stop at an end stop left out of this tick
#endif
    if (n) p += ((e->dir & bit) == pos) ? n : -(int16_t)n;
    for (uint8_t i = ev_qt[a]; i != ev_qh[a]; i = (i + 1) & (EV_Q - 1)) {
        e = &ev_q[a][i];
        p += ((e->dir & bit) == pos) ? e->n : -(int16_t)e->n;
    }
    return p;
}

void fts_ev_flush(void)
{
    for (uint8_t a = 0; a < 4; ++a) {
        const int16_t p = fts_ev_pending(a);
        fts_position[a] -= p;
#ifdef FTS_HARMONICS
        // the electrical index went with the position; the phase goes back to rest below
        if (a < FTS_HC_AXES) fts_hc_idx[a] = (uint8_t)(fts_hc_idx[a] - (uint8_t)p) & 31;
#endif
        ev_act[a].n = 0;
        ev_qt[a] = ev_qh[a];
    }
#ifdef FTS_HARMONICS
    fts_hc_rest();
#endif
    // A stop from an interrupt that came inside the producer and never returns to it (power
    // panic: it plans its retract and waits for it): the next ticks must produce again.
    ev_producing = 0;
#ifdef EV_ENDSTOPS
    ev_cut[0] = ev_cut[1] = 0;
    ev_stop = 0;
#endif
}

void fts_ev_start(void)
{
    for (uint8_t a = 0; a < 4; ++a) { ev_act[a].n = 0; ev_qt[a] = ev_qh[a] = 0; }
    ev_tick = TCNT1 + EV_KICK + 2;
    OCR1B = ev_tick;
    ev_producing = 0; ev_in_b = 0;
#ifdef EV_ENDSTOPS
    ev_cut[0] = ev_cut[1] = 0;
    ev_stop = 0;
#endif
    ev_compb_on = 1;
}

#ifdef EV_ENDSTOPS
void fts_ev_kick(void)
{
    const uint8_t sreg = SREG;
    cli();
    // (compare B masked: stopped, or in its own frame. At rest nothing hangs on the time line.)
    if (ev_compb_on && (TIMSK1 & _BV(OCIE1B)) && !ev_producing && !ev_in_b && !ev_stop && !fts_busy() && fts_ev_idle()) {
        ev_tick = TCNT1 + EV_KICK;
        OCR1B = ev_tick;
    }
    SREG = sreg;
}
#endif

void fts_ev_resync(void)
{
    // The earliest time that is due: if it has passed by more than a moment (the interrupt for
    // it may just be pending), everything moves later by that much.
    const uint16_t now = TCNT1;
    int16_t late = (int16_t)(now - ev_tick);
    if (ev_act[0].n) { const int16_t l = (int16_t)(now - OCR1A); if (l > late) late = l; }
    if (ev_act[1].n) { const int16_t l = (int16_t)(now - OCR1C); if (l > late) late = l; }
    if (late > 0 && (uint16_t)late > fts_ev_late_max[1]) fts_ev_late_max[1] = (uint16_t)late;
    if (late > EV_LATE_RESYNC) { ev_shift((uint16_t)late + EV_KICK); ++fts_ev_stat[2]; }
    // idle X / Y with a tick queued: let their interrupt take it
    if (!ev_act[0].n && ev_qh[0] != ev_qt[0]) OCR1A = TCNT1 + EV_KICK;
    if (!ev_act[1].n && ev_qh[1] != ev_qt[1]) OCR1C = TCNT1 + EV_KICK;
    if ((int16_t)(OCR1B - TCNT1) < EV_KICK) OCR1B = TCNT1 + EV_KICK;
}
#ifdef __cplusplus
}
#endif
#endif // FTS_EVENT_IMPLEMENTATION
#endif // FTS_EVENT_AVR_H
