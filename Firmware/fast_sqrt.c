// fast_sqrt: square root of a float, bit for bit equal to avr-libc's sqrt() (correctly rounded, IEEE 754
// round to nearest), in about half the cycles. Used by the planner, which takes ~14 square roots per move
// (issue 131). Positive normal numbers take the fast path below; zero, subnormals, negative numbers, inf
// and NaN go to avr-libc's sqrt().
//
// Fast path, for x = M * 2^(E-23) with the 24 bit mantissa M:
//   t = M / 2^23 * (1 or 2) in [1, 4), so that sqrt(x) = sqrt(t) * 2^floor(E/2) and sqrt(t) in [1, 2).
//   1. s0 ~ sqrt(t) and y ~ 1/sqrt(t) (Q1.15) by linear interpolation in a 33 entry table (16 intervals
//      on [1, 2) and 16 on [2, 4), 8 bit interpolation fraction), good to about 13 and 11 bits.
//   2. One Newton step with the remainder: q = s0 * 2^8 + y * (t - s0^2) / 2, a 24 bit estimate of the
//      result mantissa within -1.16 .. +1.13 of sqrt(N), N = t * 2^46 (the exact radicand, an integer).
//      (The table nodes are shifted to centre the interpolation error, see fast_sqrt_tab.h; a 65 entry
//      table is 128 B bigger and 3 cycles faster.)
//   3. Exact remainder R = N - q^2 (mod 2^32, |R| < 2^27) decides the correctly rounded result:
//      q + 1 if R > q, q - 1 if R <= -q, else q. (round(sqrt(N)) = q + k with k the unique integer for
//      which (q + k - 1/2)^2 < N < (q + k + 1/2)^2; N is an integer so no ties.)
// prototype/input_shaping/host/fast_sqrt_model.c is the same algorithm in C, checked on the host against
// the correctly rounded sqrtf() for all 2^31 non-negative floats; prototype/input_shaping/avr/fast_sqrt_test.c
// runs this code in simavr against avr-libc's sqrt(): every 61st mantissa with both exponent parities
// by default (as CI runs it), every mantissa with -DFAST_SQRT_ALL.
#include <stdint.h>
#include <math.h>
#include <avr/io.h>
#include <avr/pgmspace.h>
#include "fast_sqrt.h"

const uint16_t fast_sqrt_tab[33 * 2] PROGMEM = {
#include "fast_sqrt_tab.h"
};

float fast_sqrt(float x)
{
    union { float f; uint32_t u; } v = { x };
    // Positive normal numbers only: 0x00800000 <= u <= 0x7f7fffff.
    if ((uint32_t)(v.u - 0x00800000UL) >= 0x7f000000UL)
        return sqrt(x);
    register uint32_t a asm("r22") = v.u;
    asm(
        // r27 = biased exponent - 1 (1..253); bit 0 = p: 1 if the unbiased exponent is odd, t in [2, 4)
        "mov  r26, r24\n\t"
        "lsl  r26\n\t"
        "mov  r27, r25\n\t"
        "rol  r27\n\t"
        "subi r27, 1\n\t"
        "ori  r24, 0x80\n\t"            // r24:r23:r22 = M
        // Z (RAMPZ) = table + 4 * (16 * p + 4 top fraction bits)
        "mov  r30, r24\n\t"
        "andi r30, 0x78\n\t"
        "lsr  r30\n\t"
        "sbrc r27, 0\n\t"
        "ori  r30, 0x40\n\t"
        "ldi  r31, 0\n\t"
        "ldi  r26, lo8(%[tab])\n\t"
        "add  r30, r26\n\t"
        "ldi  r26, hi8(%[tab])\n\t"
        "adc  r31, r26\n\t"
        "ldi  r26, hh8(%[tab])\n\t"
        "adc  r26, __zero_reg__\n\t"
        "out  %[rampz], r26\n\t"
        // r26 = u: the next 8 fraction bits
        "mov  r26, r23\n\t"
        "mov  r25, r24\n\t"
        "lsr  r25\n\t"
        "ror  r26\n\t"
        "lsr  r25\n\t"
        "ror  r26\n\t"
        "lsr  r25\n\t"
        "ror  r26\n\t"
        "elpm r18, Z+\n\t"              // S0
        "elpm r19, Z+\n\t"
        "elpm r20, Z+\n\t"              // Y0
        "elpm r21, Z+\n\t"
        "elpm r25, Z+\n\t"              // S1
        "elpm r0, Z+\n\t"
        "sub  r25, r18\n\t"
        "sbc  r0, r19\n\t"              // r0:r25 = S1 - S0
        "elpm r1, Z+\n\t"               // Y1 (r1 is restored to 0 at the end; interrupts clear their own)
        "elpm r31, Z\n\t"
        "sub  r1, r20\n\t"
        "sbc  r31, r21\n\t"
        "mov  r30, r1\n\t"              // r31:r30 = Y1 - Y0, always negative
        // s0 = S0 + ((S1 - S0) * u >> 8)
        "mul  r0, r26\n\t"
        "add  r18, r0\n\t"
        "adc  r19, r1\n\t"
        "mul  r25, r26\n\t"
        "clr  r25\n\t"
        "add  r18, r1\n\t"
        "adc  r19, r25\n\t"             // r19:r18 = s0
        // y = Y0 + floor((Y1 - Y0) * u / 256), Y1 - Y0 < 0: its high byte is taken as signed
        "mul  r31, r26\n\t"
        "add  r20, r0\n\t"
        "adc  r21, r1\n\t"
        "sub  r21, r26\n\t"
        "mul  r30, r26\n\t"
        "clr  r30\n\t"
        "add  r20, r1\n\t"
        "adc  r21, r30\n\t"             // r21:r20 = y
        // r30:r26:r25 = t * 2^30 mod 2^24 = (M << 8 or M << 7) mod 2^24
        "mov  r30, r23\n\t"
        "mov  r26, r22\n\t"
        "clr  r25\n\t"
        "sbrc r27, 0\n\t"
        "rjmp 1f\n\t"
        "mov  r31, r24\n\t"
        "lsr  r31\n\t"
        "ror  r30\n\t"
        "ror  r26\n\t"
        "ror  r25\n"
        "1:\n\t"
        // minus s0^2 mod 2^24; r30:r26 = rh = (t * 2^30 - s0^2) >> 8, a small signed number
        "clr  r31\n\t"
        "mul  r18, r18\n\t"
        "sub  r25, r0\n\t"
        "sbc  r26, r1\n\t"
        "sbc  r30, r31\n\t"
        "mul  r18, r19\n\t"
        "sub  r26, r0\n\t"
        "sbc  r30, r1\n\t"
        "sub  r26, r0\n\t"
        "sbc  r30, r1\n\t"
        "mul  r19, r19\n\t"
        "sub  r30, r0\n\t"
        // P = rh * y, bytes 3..1 in r31:r25:r24 (unsigned product, then minus y << 16 if rh < 0)
        "clr  r25\n\t"
        "mul  r26, r20\n\t"
        "mov  r24, r1\n\t"
        "mul  r26, r21\n\t"
        "add  r24, r0\n\t"
        "adc  r25, r1\n\t"
        "mul  r30, r20\n\t"
        "add  r24, r0\n\t"
        "adc  r25, r1\n\t"
        "adc  r31, r31\n\t"
        "mul  r30, r21\n\t"
        "add  r25, r0\n\t"
        "adc  r31, r1\n\t"
        "sbrs r30, 7\n\t"
        "rjmp 2f\n\t"
        "sub  r25, r20\n\t"
        "sbc  r31, r21\n"
        "2:\n\t"
        // d = P >> 15 (r31:r25), q = (s0 << 8 | 1) + d in r19:r18:r24
        "lsl  r24\n\t"
        "rol  r25\n\t"
        "rol  r31\n\t"
        "ldi  r24, 1\n\t"
        "ldi  r26, 0\n\t"
        "sbrc r31, 7\n\t"
        "ldi  r26, 0xff\n\t"
        "add  r24, r25\n\t"
        "adc  r18, r31\n\t"
        "adc  r19, r26\n\t"
        // R = N - q^2 mod 2^32 in r21:r20:r26:r25, N mod 2^32 = M << 24 or M << 23
        "clr  r25\n\t"
        "clr  r26\n\t"
        "clr  r20\n\t"
        "mov  r21, r22\n\t"
        "sbrc r27, 0\n\t"
        "rjmp 3f\n\t"
        "lsr  r23\n\t"
        "ror  r21\n\t"
        "ror  r20\n"
        "3:\n\t"
        "clr  r30\n\t"
        "mul  r24, r24\n\t"
        "sub  r25, r0\n\t"
        "sbc  r26, r1\n\t"
        "sbc  r20, r30\n\t"
        "sbc  r21, r30\n\t"
        "mul  r24, r18\n\t"
        "sub  r26, r0\n\t"
        "sbc  r20, r1\n\t"
        "sbc  r21, r30\n\t"
        "sub  r26, r0\n\t"
        "sbc  r20, r1\n\t"
        "sbc  r21, r30\n\t"
        "mul  r24, r19\n\t"
        "sub  r20, r0\n\t"
        "sbc  r21, r1\n\t"
        "sub  r20, r0\n\t"
        "sbc  r21, r1\n\t"
        "mul  r18, r18\n\t"
        "sub  r20, r0\n\t"
        "sbc  r21, r1\n\t"
        "mul  r18, r19\n\t"
        "sub  r21, r0\n\t"
        "sub  r21, r0\n\t"
        // q + 1 if R > q, q - 1 if R + q < 1
        "cp   r24, r25\n\t"
        "cpc  r18, r26\n\t"
        "cpc  r19, r20\n\t"
        "cpc  r30, r21\n\t"
        "brge 4f\n\t"
        "subi r24, 0xff\n\t"
        "sbci r18, 0xff\n\t"
        "sbci r19, 0xff\n\t"
        "rjmp 5f\n"
        "4:\n\t"
        "add  r25, r24\n\t"
        "adc  r26, r18\n\t"
        "adc  r20, r19\n\t"
        "adc  r21, r30\n\t"
        "cpi  r25, 1\n\t"
        "cpc  r26, r30\n\t"
        "cpc  r20, r30\n\t"
        "cpc  r21, r30\n\t"
        "brge 5f\n\t"
        "subi r24, 1\n\t"
        "sbci r18, 0\n\t"
        "sbci r19, 0\n"
        "5:\n\t"
        // pack: biased result exponent (r27 >> 1) + 64
        "lsr  r27\n\t"
        "subi r27, -64\n\t"
        "lsl  r19\n\t"
        "lsr  r27\n\t"
        "ror  r19\n\t"
        "mov  r22, r24\n\t"
        "mov  r23, r18\n\t"
        "mov  r24, r19\n\t"
        "mov  r25, r27\n\t"
        "clr  __zero_reg__"
        : "+r" (a)
        : [tab] "i" (fast_sqrt_tab), [rampz] "I" (_SFR_IO_ADDR(RAMPZ))
        : "r0", "r18", "r19", "r20", "r21", "r26", "r27", "r30", "r31");
    v.u = a;
    return v.f;
}
