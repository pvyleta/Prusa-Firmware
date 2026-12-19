; FTS_EVENT step interrupts, hand-written. Each of X and Y has its own Timer1 compare channel
; (X: compare A, Y: compare C), so an interrupt knows its axis and needs no search.
; Per axis (ev_act[k], 8 bytes): t (3 bytes, 1/256 timer count), dt (3 bytes), n steps left in
; this tick, dir (PORTL bit). Only the fraction of t (byte 0) lives in ev_act: its timer count
; is the axis' compare register itself, which holds the time of the next step whenever n is not
; 0 (the tick boundary writes that register only while n is 0, with interrupts off). When n
; reaches 0 the next planned tick of that axis comes from its queue (ev_q[k][EV_Q], ev_qt[k] /
; ev_qh[k]) and its direction is set right then: a tick has one direction, and its first step
; is still ahead.
; The compare interrupt stays enabled: with n = 0 an entry takes the next tick from the queue,
; if there is one (the tick boundary queues every tick and, for an idle axis, sets the compare
; just ahead), and an entry before the step time (a stale match) changes nothing.
; The compare register is written first and the timer read after: with more than EV_SPIN
; counts to go at that read the match is still ahead for certain (a write also blocks a match
; in the following timer clock), anything closer is waited for here.
; Registers: r22-r25 and SREG, Z in the refill. One step per entry costs 85 cycles with the
; interrupt response (5.3 us).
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
    push  r22
    push  r23
    lds   r24, ev_act + 8 * \k + 6
    tst   r24
    breq  .Lnext\k                  ; idle: a tick may have been queued since
    lds   r22, \ocrl                ; r23:r22 = step time (not through the timer's TEMP)
    lds   r23, \ocrh
    lds   r24, m(TCNT1L)
    lds   r25, m(TCNT1H)
    sub   r24, r22
    sbc   r25, r23                  ; now - step time
    brpl  .Lstep\k                  ; due or late (the usual entry)
    adiw  r24, EV_SPIN
    brmi  .Lexit\k                  ; a stale match: the compare is at the step time already
.Lspin\k:
    lds   r24, m(TCNT1L)
    lds   r25, m(TCNT1H)
    sub   r24, r22
    sbc   r25, r23
    brmi  .Lspin\k
.Lstep\k:
    ldi   r24, 1 << \k              ; the step edge (both edges step). Not sbi: simavr does
    out   io(PINC), r24             ; that as read-modify-write and toggles other pins too
    lds   r24, ev_act + 8 * \k + 6
    dec   r24
    sts   ev_act + 8 * \k + 6, r24
    breq  .Lnext\k                  ; tick done (its last t + dt is not needed)
    lds   r24, ev_act + 8 * \k + 0  ; t += dt
    lds   r25, ev_act + 8 * \k + 3
    add   r24, r25
    sts   ev_act + 8 * \k + 0, r24
    lds   r24, ev_act + 8 * \k + 4
    adc   r22, r24
    lds   r24, ev_act + 8 * \k + 5
    adc   r23, r24
.Lset\k:
    sts   \ocrh, r23                ; the compare at the next step, then look at the timer:
    sts   \ocrl, r22                ; more than EV_SPIN counts to go and the match is certain
    lds   r24, m(TCNT1L)
    lds   r25, m(TCNT1H)
    sub   r24, r22
    sbc   r25, r23
    adiw  r24, EV_SPIN
    brpl  .Lnear\k
.Lexit\k:
    pop   r23
    pop   r22
    pop   r25
    pop   r24
    out   io(SREG), r24
    pop   r24
    reti
.Lnear\k:
    sbiw  r24, EV_SPIN
    brpl  .Lstep\k                  ; due already
    rjmp  .Lspin\k
    ; the next tick from the queue, if there is one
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
    ld    r22, Z+                   ; t: to the compare register, at .Lset
    ld    r23, Z+
    ld    r24, Z+
    sts   ev_act + 8 * \k + 3, r24
    ld    r24, Z+
    sts   ev_act + 8 * \k + 4, r24
    ld    r24, Z+
    sts   ev_act + 8 * \k + 5, r24
    ld    r24, Z+
    sts   ev_act + 8 * \k + 6, r24
    ld    r25, Z
    pop   r31
    pop   r30
    lds   r24, m(PORTL)             ; direction of the new tick, before its first step
    eor   r25, r24
    andi  r25, 1 << \k
    eor   r24, r25
    sts   m(PORTL), r24
    rjmp  .Lset\k
.endm

EVAXIS 0, TIMER1_COMPA_vect, m(OCR1AL), m(OCR1AH)
EVAXIS 1, TIMER1_COMPC_vect, m(OCR1CL), m(OCR1CH)

; Compare B (tick boundary, Z and E steps, producer): the frame around ev_compb() in main.c.
; Compare B is masked at once, then everything runs with interrupts on, the saving and
; restoring of the registers too. It is let in again only in the last instructions before
; reti, with interrupts off: so it never nests on a frame that is about to be dropped, and X
; and Y steps wait about 2.5 us for this at most.
; If its compare time has passed while it was masked, the compare is set just ahead (real
; hardware would keep the flag and come back at once anyway; simavr drops a flag raised while
; masked).
#define EV_KICK 3
    .section .text.TIMER1_COMPB_vect, "ax", @progbits
    .global TIMER1_COMPB_vect
TIMER1_COMPB_vect:
    push  r24
    in    r24, io(SREG)
    push  r24
    lds   r24, m(TIMSK1)
    andi  r24, ~(1 << OCIE1B)
    sts   m(TIMSK1), r24
    sei
    push  r25
    push  r18
    push  r19
    push  r0
    push  r1
    clr   r1
    in    r0, io(RAMPZ)
    push  r0
    push  r20
    push  r21
    push  r22
    push  r23
    push  r26
    push  r27
    push  r30
    push  r31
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
    out   io(RAMPZ), r0
    pop   r1
    pop   r0
    cli
    lds   r24, m(TIMSK1)
    ori   r24, 1 << OCIE1B
    sts   m(TIMSK1), r24
    lds   r24, m(OCR1BL)
    lds   r25, m(OCR1BH)
    lds   r18, m(TCNT1L)
    lds   r19, m(TCNT1H)
    sub   r24, r18
    sbc   r25, r19
    sbiw  r24, EV_KICK
    brpl  1f
    subi  r18, lo8(-EV_KICK)
    sbci  r19, hi8(-EV_KICK)
    sts   m(OCR1BH), r19
    sts   m(OCR1BL), r18
1:  pop   r19
    pop   r18
    pop   r25
    pop   r24
    out   io(SREG), r24
    pop   r24
    reti
