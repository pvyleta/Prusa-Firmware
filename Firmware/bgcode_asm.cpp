// Hand-written AVR inner loops of the binary G-code converter (bgcode.cpp), build option BGCODE.
// The C++ code in bgcode.cpp does the same and is used on the host; it also handles everything these loops
// leave to it (input refills, the end of a ring slot, MeatPack commands, a full text buffer).
#ifdef __AVR__
#include <stdint.h>
#include <avr/pgmspace.h>

// ---- bg_hs_run(HsState *s): heatshrink 12/4 symbols while they surely fit -----------------------------
// HsState: 0 wp, 2 ip, 4 lim, 6 wend, 8 wbase, 10 vbase, 12 ring, 14 bits, 15 m, 16 err, 17 soft (see bgcode.cpp).
// A symbol takes <= 3 input bytes and gives 1 to 16 output bytes. Runs K steps at a time, K <= (lim - ip) / 4,
// so the input is not checked per byte. soft: a reference may run up to 15 bytes over wend (the ring goes on
// there); K counts output bytes, K <= wend - wp. Else K counts symbols, K <= (wend - wp) / 16. Returns when K
// is 0, or on a bad reference. The ring is one block of 4096 B.
// Registers: X wp, Y ip, r2:3 lim, r4:5 wend, r6:7 wbase, r8:9 vbase, r10:11 ring, r12 bits, r13 m, r16 K,
// r21 soft.
__asm__(R"ASM(
    .section .text.bg_hs_run,"ax",@progbits
    .global bg_hs_run
    .type bg_hs_run, @function
    ; the next 8 bits of the input in \R
    .macro BG_GET8 R
    ld \R, Y+
    tst r13
    breq 9f
    mul \R, r13
    mov \R, r1
    or \R, r12
    mov r12, r0
    clr r1
9:
    .endm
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
    ldd r21, Z+1
.Lhs_budget:
    clr r17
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
    brcs .Lhs_out
    sbrc r21, 0
    rjmp 4f
    lsr r23
    ror r22
    lsr r23
    ror r22
    lsr r23
    ror r22
    lsr r23
    ror r22
4:  tst r23
    breq 2f
    ldi r22, 255
2:  cp r22, r24
    brsh 3f
    mov r24, r22
3:  mov r16, r24
    tst r16
    brne .Lhs_sym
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
.Lhs_err:
    ldi r17, 1
    rjmp .Lhs_out
.Lhs_sym:
    tst r13
    brne 1f
    ld r12, Y+
    ldi r18, 1
    mov r13, r18
1:  lsl r12
    brcc .Lhs_ref
    lsl r13
    BG_GET8 r18
    st X+, r18
    dec r16
    brne .Lhs_sym
    rjmp .Lhs_budget
.Lhs_ref:
    lsl r13
    BG_GET8 r18
    BG_GET8 r19
    ; off r25:r24 = (a << 4 | b >> 4) + 1, n r19 = (b & 15) + 1
    mov r24, r19
    swap r24
    andi r24, 0x0F
    mov r25, r18
    swap r25
    mov r20, r25
    andi r20, 0xF0
    or r24, r20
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
    ; what K loses: the bytes (soft) or one symbol
    mov r20, r19
    sbrs r21, 0
    ldi r20, 1
    ; ring index of the source: (wp + wbase - off) & 0xFFF
    movw r22, r26
    add r22, r6
    adc r23, r7
    sub r22, r24
    sbc r23, r25
    andi r23, 0x0F
    movw r30, r10
    add r30, r22
    adc r31, r23
    ; runs over the end of the ring only from its last 256 B, if index low + n > 256
    cpi r23, 0x0F
    brne .Lhs_copy
    mov r18, r22
    add r18, r19
    brcc .Lhs_copy
    breq .Lhs_copy
    sub r19, r18
1:  ld r0, Z+
    st X+, r0
    dec r19
    brne 1b
    movw r30, r10
    mov r19, r18
.Lhs_copy:
    ld r18, Z+
    st X+, r18
    dec r19
    breq 1f
    ld r18, Z+
    st X+, r18
    dec r19
    brne .Lhs_copy
1:  sub r16, r20
    breq 2f
    brcs 2f
    rjmp .Lhs_sym
2:  rjmp .Lhs_budget
    .size bg_hs_run, .-bg_hs_run
)ASM");

// ---- bg_mp_run(MpState *s): MeatPack -> text ---------------------------------------------------------------
// MpState: 0 p, 2 end, 4 tp, 6 oend, 8 tbl, 10 nl, 11 add_space, 12 fq, 13 cbuf, 14 mode (see bgcode.cpp).
// Runs K = min(end - p, (oend - tp) / 4) bytes at a time (a byte gives <= 4 text bytes) and returns when K is 0.
// The whole of libbgcode's MeatPack::unbinarize(): packed bytes by their class from bg_mp_pair, comments
// (packing off) and the 0xFF commands.
// Registers: Y p, X tp, r2:3 end, r4:5 oend, r6:7 tbl, r11 ' ', r12 the 12th packed character (' ' or 'E'),
// r13 K, r14 fq, r15 cbuf, r16 nl, r17 add_space, r20 mode.
__asm__(R"ASM(
    .section .text.bg_mp_run,"ax",@progbits
    .global bg_mp_run
    .type bg_mp_run, @function
    ; a parameter letter in \R: a space first if the line began with G
    .macro BG_PARAM R
    sbrc r17, 0
    st X+, r11
    st X+, \R
    .endm
    ; the 12th packed character: a space (ends the space insertion), or E as a parameter
    .macro BG_E
    cpse r12, r11
    rjmp 7f
    clr r17
7:  BG_PARAM r12
    .endm
    .macro BG_NEXT
    dec r13
    breq 8f
    rjmp .Lmp_byte
8:  rjmp .Lmp_budget
    .endm
bg_mp_run:
    push r2
    push r3
    push r4
    push r5
    push r6
    push r7
    push r11
    push r12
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
    ld r20, Z
    ldi r24, 0x20
    mov r11, r24
    movw r30, r6
    adiw r30, 11
    lpm r12, Z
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
2:  sbrs r20, 1
    rjmp 4f
    ; a 0xFF is pending: if it turns out to be data, its text comes on top of the next byte's
    tst r22
    breq 4f
    dec r22
4:  cp r22, r24
    brsh 3f
    mov r24, r22
3:  mov r13, r24
    tst r13
    brne .Lmp_resume
    rjmp .Lmp_out
.Lmp_resume:
    mov r24, r20
    andi r24, 6
    breq 1f
    rjmp .Lmp_st_byte
1:  sbrs r20, 0
    rjmp .Lmp_plain
.Lmp_byte:
    ld r18, Y+
    tst r14
    brne .Lmp_full
    mov r30, r18
    ldi r31, 0
    lsl r30
    rol r31
    subi r30, lo8(-(bg_mp_pair))
    sbci r31, hi8(-(bg_mp_pair))
    lpm r24, Z+
    cpi r24, 0x20
    brlo .Lmp_gen
    lpm r25, Z
    st X+, r24
    st X+, r25
    ldi r16, 2
    dec r13
    brne .Lmp_byte
    rjmp .Lmp_budget
.Lmp_full:
    cpi r18, 0xFF
    brne 1f
    rjmp .Lmp_ff
1:  mov r24, r18
    rcall .Lmp_emit
    tst r15
    breq 2f
    mov r24, r15
    clr r15
    rcall .Lmp_emit
2:  dec r14
    BG_NEXT
.Lmp_gen:
    cpi r24, 3
    brsh .Lmp_c3
    cpi r24, 1
    brne .Lmp_gp
    ; 1: newline (once), whatever the high nibble is
    clr r17
    cpi r16, 1
    breq 1f
    ldi r16, 1
    ldi r24, 0x0A
    st X+, r24
1:  BG_NEXT
.Lmp_gp:
    ; 2: G + digit. G at the start of a line turns the space insertion on, else it is a parameter
    ldi r24, 0x47
    cpi r16, 2
    breq 1f
    ldi r17, 1
    rjmp 2f
1:  sbrc r17, 0
    st X+, r11
2:  st X+, r24
.Lmp_digit:
    lpm r25, Z
    st X+, r25
    ldi r16, 2
    BG_NEXT
.Lmp_c3:
    cpi r24, 5
    brsh .Lmp_c5
    lpm r19, Z
    cpi r24, 3
    brne .Lmp_xp
    ; 3: a full character follows, then the digit. With the full character in reach: both at once
    mov r24, r13
    cpi r24, 2
    brlo 2f
    ld r24, Y+
    cpi r24, 0xFF
    breq 1f
    dec r13
    rcall .Lmp_emit
    st X+, r19
    ldi r16, 2
    BG_NEXT
1:  sbiw r28, 1
2:  mov r15, r19
    inc r14
    BG_NEXT
.Lmp_xp:
    ; 4: X + digit
    ldi r24, 0x58
    BG_PARAM r24
    st X+, r19
    ldi r16, 2
    BG_NEXT
.Lmp_c5:
    brne .Lmp_c6
    ; 5: digit + newline
    lpm r25, Z
    st X+, r25
    ldi r24, 0x0A
    st X+, r24
    clr r17
    ldi r16, 1
    BG_NEXT
.Lmp_c6:
    cpi r24, 7
    brsh 1f
    rjmp .Lmp_ff
1:  brne .Lmp_c8
    ; 7: E or space + digit
    BG_E
    rjmp .Lmp_digit
.Lmp_c8:
    cpi r24, 9
    brsh .Lmp_c9
    ; 8: digit + E or space
    lpm r25, Z
    st X+, r25
    BG_E
    ldi r16, 2
    BG_NEXT
.Lmp_c9:
    brne .Lmp_other
    ; 9: digit, and a full character follows
    lpm r25, Z
    st X+, r25
    ldi r16, 2
    mov r24, r13
    cpi r24, 2
    brlo 2f
    ld r24, Y+
    cpi r24, 0xFF
    breq 1f
    dec r13
    rcall .Lmp_emit
    BG_NEXT
1:  sbiw r28, 1
2:  inc r14
    BG_NEXT
.Lmp_other:
    ; 10: the rare pairs, nibble by nibble
    mov r19, r18
    andi r19, 0x0F
    swap r18
    andi r18, 0x0F
    cpi r19, 0x0F
    breq 2f
    mov r24, r19
    rcall .Lmp_nib
    cpi r18, 0x0F
    breq 1f
    mov r24, r18
    rcall .Lmp_nib
    BG_NEXT
1:  inc r14
    BG_NEXT
2:  inc r14
    movw r30, r6
    add r30, r18
    adc r31, r1
    lpm r15, Z
    BG_NEXT
    ; ---- comments: packing off, plain text but for the space insertion
.Lmp_plain:
    ld r24, Y+
    cpi r24, 0x80
    brsh 2f
    ldi r30, lo8(bg_tclass)
    ldi r31, hi8(bg_tclass)
    add r30, r24
    adc r31, r1
    lpm r25, Z
    tst r25
    brne 3f
1:  st X+, r24
    ldi r16, 2
    dec r13
    brne .Lmp_plain
    rjmp .Lmp_budget
2:  cpi r24, 0xFF
    brne 1b
    rjmp .Lmp_ff
3:  rcall .Lmp_emit_cls
    dec r13
    brne .Lmp_plain
    rjmp .Lmp_budget
    ; ---- 0xFF and what follows it: 0xFF 0xFF and a command byte, or a lone 0xFF, which is data
.Lmp_ff:
    sbrc r20, 1
    rjmp 1f
    ori r20, 2
    rjmp .Lmp_st_next
1:  andi r20, 0xFD
    ori r20, 4
.Lmp_st_next:
    dec r13
    breq 1f
    rjmp .Lmp_resume
1:  rjmp .Lmp_budget
.Lmp_st_byte:
    ld r18, Y+
    cpi r18, 0xFF
    breq .Lmp_ff
    sbrs r20, 2
    rjmp .Lmp_lone
    andi r20, 0xFB
    cpi r18, 251
    brne 1f
    ori r20, 1
    rjmp .Lmp_st_next
1:  cpi r18, 250
    breq 2f
    cpi r18, 249
    brne 3f
2:  andi r20, 0xFE
    rjmp .Lmp_st_next
3:  cpi r18, 247
    brne 4f
    ldi r24, lo8(bg_mp_tbl_e)
    ldi r25, hi8(bg_mp_tbl_e)
    ldi r18, 0x45
    rjmp 5f
4:  cpi r18, 246
    brne .Lmp_st_next
    ldi r24, lo8(bg_mp_tbl)
    ldi r25, hi8(bg_mp_tbl)
    ldi r18, 0x20
5:  movw r6, r24
    mov r12, r18
    rjmp .Lmp_st_next
.Lmp_lone:
    ; the 0xFF before this byte was data; this byte goes through its own loop next
    andi r20, 0xFD
    sbiw r28, 1
    ldi r24, 0xFF
    sbrs r20, 0
    rjmp 2f
    tst r14
    brne 1f
    inc r14
    inc r14
    rjmp .Lmp_resume
1:  st X+, r24
    ldi r16, 2
    dec r14
    tst r15
    breq 3f
    mov r24, r15
    clr r15
    rcall .Lmp_emit
    rjmp .Lmp_resume
2:  st X+, r24
    ldi r16, 2
3:  rjmp .Lmp_resume
.Lmp_out:
    pop r31
    pop r30
    st Z+, r28
    st Z+, r29
    adiw r30, 2
    st Z+, r26
    st Z+, r27
    adiw r30, 2
    st Z+, r6
    st Z+, r7
    st Z+, r16
    st Z+, r17
    st Z+, r14
    st Z+, r15
    st Z, r20
    pop r29
    pop r28
    pop r17
    pop r16
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r7
    pop r6
    pop r5
    pop r4
    pop r3
    pop r2
    ret
    ; packed nibble r24 (not 0xF) as text
.Lmp_nib:
    movw r30, r6
    add r30, r24
    adc r31, r1
    lpm r24, Z
    ; text byte r24 with libbgcode's space re-insertion (bg_tclass: 0 plain, 1 parameter, 2 G, 3 newline,
    ; 4 space); uses r25 and Z
.Lmp_emit:
    cpi r24, 0x80
    brsh .Lmp_e_plain
    ldi r30, lo8(bg_tclass)
    ldi r31, hi8(bg_tclass)
    add r30, r24
    adc r31, r1
    lpm r25, Z
.Lmp_emit_cls:
    cpi r25, 1
    brlo .Lmp_e_plain
    breq .Lmp_e_param
    cpi r25, 3
    brlo .Lmp_e_g
    breq .Lmp_e_nl
    clr r17
.Lmp_e_plain:
    st X+, r24
    ldi r16, 2
    ret
.Lmp_e_g:
    cpi r16, 2
    breq .Lmp_e_param
    ldi r17, 1
    rjmp .Lmp_e_plain
.Lmp_e_param:
    sbrc r17, 0
    st X+, r11
    rjmp .Lmp_e_plain
.Lmp_e_nl:
    clr r17
    cpi r16, 1
    breq 1f
    st X+, r24
1:  ldi r16, 1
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
// ---- bg_spi_tx(src): 512 B from src to SPI, one byte every 18 cycles ----------------------------------
// A byte takes 16 cycles at F_CPU/2. Waiting for SPIF after each byte makes it 24; here the next byte follows by
// the clock instead (an interrupt in between only makes it later). No transfer may be running at the call.
// Returns 0 if a byte was written too early after all (WCOL), else 1; SPIF and WCOL are cleared.
__asm__(R"ASM(
    .section .text.bg_spi_tx,"ax",@progbits
    .global bg_spi_tx
    .type bg_spi_tx, @function
bg_spi_tx:
    movw r26, r24
    ldi r24, 0
1:  ld r18, X+
    out 0x2E, r18
    ld r18, X+
    lpm
    lpm
    lpm
    lpm
    lpm
    out 0x2E, r18
    lpm
    lpm
    lpm
    lpm
    dec r24
    brne 1b
    lpm
    lpm
    in r24, 0x2D
    in r0, 0x2E
    com r24
    bst r24, 6
    clr r24
    bld r24, 0
    ret
    .size bg_spi_tx, .-bg_spi_tx
)ASM");
#endif
