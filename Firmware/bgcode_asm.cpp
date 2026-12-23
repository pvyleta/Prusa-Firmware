// Hand-written AVR inner loops of the binary G-code converter (bgcode.cpp), build option BGCODE.
// The C++ code in bgcode.cpp does the same and is used on the host; it also handles everything these loops
// leave to it (input refills, the end of a ring slot, MeatPack commands, a full text buffer).
#ifdef __AVR__
#include <stdint.h>
#include <avr/pgmspace.h>

// ---- bg_hs_run(HsState *s): heatshrink 12/4 symbols while they surely fit -----------------------------
// HsState: 0 wp, 2 ip, 4 lim, 6 wend, 8 wbase, 10 vbase, 12 slots, 14 bits, 15 m, 16 err (see bgcode.cpp).
// Runs K = min((lim - ip) / 4, (wend - wp) / 16) symbols at a time (a symbol takes <= 3 input bytes and
// gives <= 16 output bytes), so no limit is checked per byte. Returns when K is 0, or on a bad reference.
// Registers: X wp, Y ip, r2:3 lim, r4:5 wend, r6:7 wbase, r8:9 vbase, r10:11 slots, r12 bits, r13 m, r16 K.
__asm__(R"ASM(
    .section .text.bg_hs_run,"ax",@progbits
    .global bg_hs_run
    .type bg_hs_run, @function
bg_hs_run:
    push r2
    push r3
    push r4
    push r5
    push r6
    push r7
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r16
    push r17
    push r28
    push r29
    push r24
    push r25
    movw r30, r24
    ld r26, Z+
    ld r27, Z+
    ld r28, Z+
    ld r29, Z+
    ld r2, Z+
    ld r3, Z+
    ld r4, Z+
    ld r5, Z+
    ld r6, Z+
    ld r7, Z+
    ld r8, Z+
    ld r9, Z+
    ld r10, Z+
    ld r11, Z+
    ld r12, Z+
    ld r13, Z+
.Lhs_budget:
    movw r24, r2
    sub r24, r28
    sbc r25, r29
    lsr r25
    ror r24
    lsr r25
    ror r24
    tst r25
    breq 1f
    ldi r24, 255
1:  movw r22, r4
    sub r22, r26
    sbc r23, r27
    lsr r23
    ror r22
    lsr r23
    ror r22
    lsr r23
    ror r22
    lsr r23
    ror r22
    tst r23
    breq 2f
    ldi r22, 255
2:  cp r22, r24
    brsh 3f
    mov r24, r22
3:  mov r16, r24
    tst r16
    brne .Lhs_sym
    clr r17
    rjmp .Lhs_out
.Lhs_sym:
    tst r13
    brne 1f
    ld r12, Y+
    ldi r17, 1
    mov r13, r17
1:  lsl r12
    brcc .Lhs_ref
    lsl r13
    ld r18, Y+
    tst r13
    breq 2f
    mul r18, r13
    mov r18, r1
    or r18, r12
    mov r12, r0
    clr r1
2:  st X+, r18
    dec r16
    brne .Lhs_sym
    rjmp .Lhs_budget
.Lhs_ref:
    lsl r13
    ld r18, Y+
    tst r13
    breq 1f
    mul r18, r13
    mov r18, r1
    or r18, r12
    mov r12, r0
    clr r1
1:  ld r19, Y+
    tst r13
    breq 2f
    mul r19, r13
    mov r19, r1
    or r19, r12
    mov r12, r0
    clr r1
2:  ; off r25:r24 = (a << 4 | b >> 4) + 1, n r19 = (b & 15) + 1
    mov r24, r19
    swap r24
    andi r24, 0x0F
    mov r25, r18
    swap r25
    mov r17, r25
    andi r17, 0xF0
    or r24, r17
    andi r25, 0x0F
    adiw r24, 1
    andi r19, 0x0F
    inc r19
    ; produced so far (vbase + wp) must reach back that far
    movw r22, r8
    add r22, r26
    adc r23, r27
    cp r22, r24
    cpc r23, r25
    brlo .Lhs_err
    ; ring index of the source: (wp + wbase - off) & 0xFFF
    movw r22, r26
    add r22, r6
    adc r23, r7
    sub r22, r24
    sbc r23, r25
    andi r23, 0x0F
    mov r21, r23
    andi r21, 0x0E
    movw r30, r10
    add r30, r21
    adc r31, r1
    ld r24, Z+
    ld r25, Z
    andi r23, 0x01
    add r24, r22
    adc r25, r23
    movw r30, r24
    ; crosses the end of its slot only if the offset in the slot is >= 256 and offset low + n > 256
    sbrs r23, 0
    rjmp .Lhs_copy
    mov r17, r22
    add r17, r19
    brcc .Lhs_copy
    breq .Lhs_copy
    mov r20, r19
    sub r20, r17
1:  ld r18, Z+
    st X+, r18
    dec r20
    brne 1b
    subi r21, -2
    andi r21, 0x0E
    movw r30, r10
    add r30, r21
    adc r31, r1
    ld r24, Z+
    ld r25, Z
    movw r30, r24
    mov r19, r17
.Lhs_copy:
    ld r18, Z+
    st X+, r18
    dec r19
    brne .Lhs_copy
    dec r16
    breq 1f
    rjmp .Lhs_sym
1:  rjmp .Lhs_budget
.Lhs_err:
    ldi r17, 1
.Lhs_out:
    pop r31
    pop r30
    st Z+, r26
    st Z+, r27
    st Z+, r28
    st Z+, r29
    adiw r30, 10
    st Z+, r12
    st Z+, r13
    st Z, r17
    pop r29
    pop r28
    pop r17
    pop r16
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop r7
    pop r6
    pop r5
    pop r4
    pop r3
    pop r2
    ret
    .size bg_hs_run, .-bg_hs_run
)ASM");

// ---- bg_mp_run(MpState *s): MeatPack -> text while packing is on ----------------------------------------
// MpState: 0 p, 2 end, 4 tp, 6 oend, 8 tbl, 10 nl, 11 add_space, 12 fq, 13 cbuf (see bgcode.cpp).
// Runs K = min(end - p, (oend - tp) / 4) bytes at a time (a byte gives <= 4 text bytes). Returns when K is
// 0 or at a 0xFF (left unread for the C++ code, which handles MeatPack commands).
// Registers: Y p, X tp, r2:3 end, r4:5 oend, r6:7 tbl, r13 K, r14 fq, r15 cbuf, r16 nl, r17 add_space.
__asm__(R"ASM(
    .section .text.bg_mp_run,"ax",@progbits
    .global bg_mp_run
    .type bg_mp_run, @function
    ; one packed nibble (not 0xF) in \R: digits and '.' are plain text, the rest goes through .Lmp_emit
    ; one nibble: digits and '.' stored as they are; E, X, G and newline (the other packed characters with
    ; NoSpaces) inline with their class from bg_tclass (E, X: param; G; newline); anything else .Lmp_emit
    .macro BG_NIB R
    movw r30, r6
    add r30, \R
    adc r31, r1
    lpm r24, Z
    cpi \R, 11
    brsh 8f
    st X+, r24
    ldi r16, 2
    rjmp 9f
8:  cpi r24, 0x0A
    breq 10f
    cpi r24, 0x47
    breq 11f
    cpi r24, 0x45
    breq 12f
    cpi r24, 0x58
    breq 12f
    rcall .Lmp_emit
    rjmp 9f
10: clr r17
    cpi r16, 1
    breq 13f
    st X+, r24
13: ldi r16, 1
    rjmp 9f
11: cpi r16, 2
    breq 12f
    ldi r17, 1
    rjmp 14f
12: tst r17
    breq 14f
    ldi r25, 0x20
    st X+, r25
14: st X+, r24
    ldi r16, 2
9:
    .endm
bg_mp_run:
    push r2
    push r3
    push r4
    push r5
    push r6
    push r7
    push r13
    push r14
    push r15
    push r16
    push r17
    push r28
    push r29
    push r24
    push r25
    movw r30, r24
    ld r28, Z+
    ld r29, Z+
    ld r2, Z+
    ld r3, Z+
    ld r26, Z+
    ld r27, Z+
    ld r4, Z+
    ld r5, Z+
    ld r6, Z+
    ld r7, Z+
    ld r16, Z+
    ld r17, Z+
    ld r14, Z+
    ld r15, Z+
.Lmp_budget:
    movw r24, r2
    sub r24, r28
    sbc r25, r29
    tst r25
    breq 1f
    ldi r24, 255
1:  movw r22, r4
    sub r22, r26
    sbc r23, r27
    lsr r23
    ror r22
    lsr r23
    ror r22
    tst r23
    breq 2f
    ldi r22, 255
2:  cp r22, r24
    brsh 3f
    mov r24, r22
3:  mov r13, r24
    tst r13
    brne .Lmp_byte
    rjmp .Lmp_out
.Lmp_byte:
    ld r18, Y+
    cpi r18, 0xFF
    brne 1f
    rjmp .Lmp_ff
1:  tst r14
    breq 2f
    rjmp .Lmp_full
2:
    mov r30, r18
    ldi r31, 0
    lsl r30
    rol r31
    subi r30, lo8(-(bg_mp_pair))
    sbci r31, hi8(-(bg_mp_pair))
    lpm r24, Z+
    tst r24
    breq .Lmp_gen
    lpm r25, Z
    st X+, r24
    st X+, r25
    ldi r16, 2
    dec r13
    brne .Lmp_byte
    rjmp .Lmp_budget
.Lmp_gen:
    mov r19, r18
    andi r19, 0x0F
    cpi r19, 0x0F
    brne 1f
    rjmp .Lmp_lofull
1:  BG_NIB r19
    cpi r19, 12
    brne 1f
    rjmp .Lmp_next
1:  swap r18
    andi r18, 0x0F
    cpi r18, 0x0F
    breq .Lmp_hifull
    BG_NIB r18
.Lmp_next:
    dec r13
    breq 1f
    rjmp .Lmp_byte
1:  rjmp .Lmp_budget
.Lmp_hifull:
    inc r14
    rjmp .Lmp_next
.Lmp_lofull:
    inc r14
    swap r18
    andi r18, 0x0F
    cpi r18, 0x0F
    brne 1f
    inc r14
    rjmp .Lmp_next
1:  movw r30, r6
    add r30, r18
    adc r31, r1
    lpm r15, Z
    rjmp .Lmp_next
.Lmp_full:
    mov r24, r18
    rcall .Lmp_emit
    tst r15
    breq 1f
    mov r24, r15
    clr r15
    rcall .Lmp_emit
1:  dec r14
    rjmp .Lmp_next
.Lmp_ff:
    sbiw r28, 1
.Lmp_out:
    pop r31
    pop r30
    st Z+, r28
    st Z+, r29
    adiw r30, 2
    st Z+, r26
    st Z+, r27
    adiw r30, 4
    st Z+, r16
    st Z+, r17
    st Z+, r14
    st Z, r15
    pop r29
    pop r28
    pop r17
    pop r16
    pop r15
    pop r14
    pop r13
    pop r7
    pop r6
    pop r5
    pop r4
    pop r3
    pop r2
    ret
    ; text byte r24 with libbgcode's space re-insertion (classes: 0 plain, 1 param, 2 G, 3 '\n', 4 ' ')
.Lmp_emit:
    clr r25
    tst r24
    brmi 1f
    ldi r30, lo8(bg_tclass)
    ldi r31, hi8(bg_tclass)
    add r30, r24
    adc r31, r1
    lpm r25, Z
1:  tst r25
    brne 2f
    st X+, r24
    ldi r16, 2
    ret
2:  cpi r25, 3
    brne 3f
    clr r17
    cpi r16, 1
    breq 21f
    st X+, r24
21: ldi r16, 1
    ret
3:  cpi r25, 4
    brne 4f
    clr r17
    st X+, r24
    ldi r16, 2
    ret
4:  cpi r25, 2
    brne 5f
    cpi r16, 2
    breq 5f
    ldi r17, 1
    rjmp 6f
5:  tst r17
    breq 6f
    ldi r25, 0x20
    st X+, r25
6:  st X+, r24
    ldi r16, 2
    ret
    .size bg_mp_run, .-bg_mp_run
)ASM");

// ---- bg_crc32(c, p, end): CRC-32 table update over p..end ----------------------------------------------
__asm__(R"ASM(
    .section .text.bg_crc32,"ax",@progbits
    .global bg_crc32
    .type bg_crc32, @function
bg_crc32:
    movw r26, r20
1:  cp r26, r18
    cpc r27, r19
    breq 2f
    ld r0, X+
    eor r0, r22
    mov r30, r0
    ldi r31, 0
    lsl r30
    rol r31
    lsl r30
    rol r31
    subi r30, lo8(-(bg_crc_table))
    sbci r31, hi8(-(bg_crc_table))
    lpm r22, Z+
    eor r22, r23
    lpm r23, Z+
    eor r23, r24
    lpm r24, Z+
    eor r24, r25
    lpm r25, Z
    rjmp 1b
2:  ret
    .size bg_crc32, .-bg_crc32
)ASM");
// ---- bg_spi_rx_crc(dst, c): 512 B from SPI into dst, CRC-32 updated between the transfers -------------
// The caller has started the first transfer (SPDR = 0xFF). Each byte: wait for it, start the next one, then
// the table step of bg_crc32 while it is on the wire (16 cycles at F_CPU/2): the CRC costs next to nothing.
// SPDR is written only after SPIF, so there is no write collision. Returns with the transfer after the 512th
// byte started (the first CRC16 byte), as readRaw()'s loop does. SPSR/SPDR: I/O 0x2D/0x2E.
__asm__(R"ASM(
    .section .text.bg_spi_rx_crc,"ax",@progbits
    .global bg_spi_rx_crc
    .type bg_spi_rx_crc, @function
bg_spi_rx_crc:
    movw r26, r24
    movw r24, r22
    movw r22, r20
    ldi r18, 0
    ldi r19, 2
    ldi r21, 0xFF
1:  in r0, 0x2D
    sbrs r0, 7
    rjmp 1b
    in r20, 0x2E
    out 0x2E, r21
    st X+, r20
    eor r20, r22
    mov r30, r20
    ldi r31, 0
    lsl r30
    rol r31
    lsl r30
    rol r31
    subi r30, lo8(-(bg_crc_table))
    sbci r31, hi8(-(bg_crc_table))
    lpm r22, Z+
    eor r22, r23
    lpm r23, Z+
    eor r23, r24
    lpm r24, Z+
    eor r24, r25
    lpm r25, Z
    subi r18, 1
    sbci r19, 0
    brne 1b
    ret
    .size bg_spi_rx_crc, .-bg_spi_rx_crc
)ASM");
#endif
