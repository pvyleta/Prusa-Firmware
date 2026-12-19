; FTS_EVENT step interrupts, hand-written. Each of X and Y has its own Timer1 compare channel
; (X: compare A, Y: compare C), so an interrupt knows its axis and needs no search.
; Per axis (ev_act[k], 8 bytes): t (3 bytes, 1/256 timer count; bytes 1-2 are the timer count),
; dt (3 bytes), n steps left in this tick, dir (PORTL bit). When n reaches 0 the next planned
; tick of that axis comes from its queue (ev_q[k][EV_Q], ev_qt[k] / ev_qh[k]) and its
; direction is set right then: a tick has one direction, and its first step is still ahead.
; The compare interrupt stays enabled: with n = 0 an entry takes the next tick from the queue,
; if there is one (the tick boundary queues every tick and, for an idle axis, sets the compare
; just ahead), and an entry before the step time (a stale match) only sets the compare again.
#include <avr/io.h>
#define EV_SPIN 6                   /* closer than this (timer counts): wait for it here */
#define EV_Q 4

#define io(r) _SFR_IO_ADDR(r)
#define m(r) _SFR_MEM_ADDR(r)

.macro EVAXIS k, vect, ocrl, ocrh
    .section .text.\vect, "ax", @progbits
    .global \vect
\vect:
    push  r24
    in    r24, io(SREG)
    push  r24
    push  r25
    push  r20
    push  r21
    push  r22
    push  r23
    lds   r24, ev_act + 8 * \k + 6
    tst   r24
    brne  .Lhave\k
    rjmp  .Lnext\k                  ; idle: a tick may have been queued since
.Lhave\k:
    lds   r22, ev_act + 8 * \k + 1  ; r23:r22 = step time
    lds   r23, ev_act + 8 * \k + 2
.Lchk\k:
    lds   r20, m(TCNT1L)
    lds   r21, m(TCNT1H)
    movw  r24, r22
    sub   r24, r20
    sbc   r25, r21                  ; counts to go
    sbiw  r24, 1
    brmi  .Lstep\k                  ; due or late
    sbiw  r24, EV_SPIN
    brmi  .Lspin\k
    sts   \ocrh, r23                ; later: compare at its time (EV_SPIN counts are more
    sts   \ocrl, r22                ; than these few instructions take)
.Lexit\k:
    pop   r23
    pop   r22
    pop   r21
    pop   r20
    pop   r25
    pop   r24
    out   io(SREG), r24
    pop   r24
    reti
.Lspin\k:
    lds   r20, m(TCNT1L)
    lds   r21, m(TCNT1H)
    movw  r24, r22
    sub   r24, r20
    sbc   r25, r21
    sbiw  r24, 1
    brpl  .Lspin\k
.Lstep\k:
    ldi   r24, 1 << \k              ; the step edge (both edges step). Not sbi: simavr does
    out   io(PINC), r24             ; that as read-modify-write and toggles other pins too
    lds   r24, ev_act + 8 * \k + 0  ; t += dt
    lds   r25, ev_act + 8 * \k + 3
    add   r24, r25
    sts   ev_act + 8 * \k + 0, r24
    lds   r24, ev_act + 8 * \k + 4
    adc   r22, r24
    lds   r24, ev_act + 8 * \k + 5
    adc   r23, r24
    sts   ev_act + 8 * \k + 1, r22
    sts   ev_act + 8 * \k + 2, r23
    lds   r24, ev_act + 8 * \k + 6
    dec   r24
    sts   ev_act + 8 * \k + 6, r24
    brne  .Lchk\k
    ; tick done: the next one from the queue, if there is one
.Lnext\k:
    lds   r24, ev_qt + \k
    lds   r25, ev_qh + \k
    cp    r24, r25
    breq  .Lexit\k                  ; none: wait for the tick boundary
    push  r30
    push  r31
    mov   r30, r24
    lsl   r30
    lsl   r30
    lsl   r30
    clr   r31
    subi  r30, lo8(-(ev_q + 8 * EV_Q * \k))
    sbci  r31, hi8(-(ev_q + 8 * EV_Q * \k))
    inc   r24
    andi  r24, EV_Q - 1
    sts   ev_qt + \k, r24
    ld    r24, Z+
    sts   ev_act + 8 * \k + 0, r24
    ld    r22, Z+
    sts   ev_act + 8 * \k + 1, r22
    ld    r23, Z+
    sts   ev_act + 8 * \k + 2, r23
    ld    r24, Z+
    sts   ev_act + 8 * \k + 3, r24
    ld    r24, Z+
    sts   ev_act + 8 * \k + 4, r24
    ld    r24, Z+
    sts   ev_act + 8 * \k + 5, r24
    ld    r24, Z+
    sts   ev_act + 8 * \k + 6, r24
    ld    r20, Z
    sts   ev_act + 8 * \k + 7, r20
    pop   r31
    pop   r30
    lds   r24, m(PORTL)             ; direction of the new tick, before its first step
    eor   r20, r24
    andi  r20, 1 << \k
    eor   r24, r20
    sts   m(PORTL), r24
    rjmp  .Lchk\k
.endm

EVAXIS 0, TIMER1_COMPA_vect, m(OCR1AL), m(OCR1AH)
EVAXIS 1, TIMER1_COMPC_vect, m(OCR1CL), m(OCR1CH)
