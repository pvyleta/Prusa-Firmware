// Host model of Firmware/fast_sqrt.c (the AVR asm fast path, step by step in C integer arithmetic),
// checked against the correctly rounded sqrtf() of the host (IEEE 754, like avr-libc's sqrt()).
//   ./fast_sqrt_model        every mantissa with both exponent parities (the fast path depends on nothing
//                            else) and all 512 sign/exponent values with 2000 mantissas each; < 1 s
//   ./fast_sqrt_model all    additionally all 2^31 non-negative floats (about 30 s)
// Also checks that Firmware/fast_sqrt_tab.h holds the values the comment there defines.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

static const uint16_t tab[33 * 2] = {
#include "../../../Firmware/fast_sqrt_tab.h"
};

static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float flt(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

static long n_down, n_keep, n_up;

static uint32_t model(uint32_t b)
{
    if ((uint32_t)(b - 0x00800000UL) >= 0x7f000000UL) return bits(sqrtf(flt(b))); // avr-libc's sqrt()
    uint8_t m0 = b, m1 = b >> 8, m2 = (b >> 16) | 0x80, em1 = ((b >> 23) & 0xff) - 1, p = em1 & 1;
    uint8_t j = (((m2 & 0x78) >> 1) | (p << 6)) >> 2;
    uint8_t u = (uint8_t)(((uint16_t)m2 << 8 | m1) >> 3);
    uint16_t S0 = tab[2 * j], Y0 = tab[2 * j + 1], S1 = tab[2 * j + 2], Y1 = tab[2 * j + 3];
    uint16_t ds = S1 - S0, dy = Y1 - Y0;
    uint16_t s0 = S0 + (uint16_t)((ds >> 8) * u) + (uint16_t)(((ds & 0xff) * u) >> 8);
    uint16_t y = Y0 + (uint16_t)((dy >> 8) * u) - (uint16_t)(u << 8) + (uint16_t)(((dy & 0xff) * u) >> 8);
    uint32_t t24 = p ? ((uint32_t)m1 << 16 | (uint32_t)m0 << 8)
                     : ((((uint32_t)m2 << 24 | (uint32_t)m1 << 16 | (uint32_t)m0 << 8) >> 1) & 0xffffff);
    uint8_t a0 = s0, a1 = s0 >> 8;
    uint32_t sq24 = (uint32_t)a0 * a0 + 2 * ((uint32_t)a0 * a1 << 8) + ((uint32_t)(uint8_t)(a1 * a1) << 16);
    uint16_t rh = (uint16_t)(((t24 - sq24) & 0xffffff) >> 8);
    uint8_t rl_ = rh, rh_ = rh >> 8, yl = y, yh = y >> 8;
    uint32_t P = (uint32_t)rl_ * yl + ((uint32_t)rl_ * yh << 8) + ((uint32_t)rh_ * yl << 8) + ((uint32_t)rh_ * yh << 16);
    if (rh_ & 0x80) P -= (uint32_t)y << 16;
    uint16_t d = (uint16_t)(P >> 15);
    uint32_t q = ((((uint32_t)s0 << 8) | 1) + (uint32_t)(int32_t)(int16_t)d) & 0xffffff;
    uint32_t nlo = p ? ((uint32_t)m0 << 24) : (((uint32_t)m1 & 1) << 31) | ((uint32_t)m0 << 23);
    uint8_t q0 = q, q1 = q >> 8, q2 = q >> 16;
    uint32_t sq = (uint32_t)q0 * q0 + (2 * (uint32_t)q0 * q1 << 8) + ((2 * (uint32_t)q0 * q2 + (uint32_t)q1 * q1) << 16)
                + ((uint32_t)(uint8_t)(2 * q1 * q2) << 24);
    int32_t R = (int32_t)(nlo - sq);
    if ((int32_t)q < R) { q++; n_up++; } else if (R + (int32_t)q < 1) { q--; n_down++; } else n_keep++;
    return ((uint32_t)((em1 >> 1) + 64) << 23) | (q & 0x7fffff);
}

static long bad;
static void check(uint32_t b)
{
    uint32_t r = model(b), e = bits(sqrtf(flt(b)));
    if (r != e && !(isnan(flt(r)) && isnan(flt(e)))) { if (bad < 5) printf("bad %08x: %08x, sqrtf %08x\n", b, r, e); bad++; }
}

int main(int argc, char **argv)
{
    for (int j = 0; j <= 32; j++) {
        double t = j < 16 ? 1 + j / 16.0 : 2 * (1 + (j - 16) / 16.0), h = j < 16 ? 1 / 16.0 : 2 / 16.0;
        double es = h * h / 8 * 0.25 * pow(t, -1.5), ey = h * h / 8 * 0.75 * pow(t, -2.5); // see fast_sqrt_tab.h
        if (tab[2 * j] != (uint16_t)lround((sqrt(t) + 0.5 * es) * 32768)
            || tab[2 * j + 1] != (uint16_t)lround((1 / sqrt(t) - 0.9 * ey) * 32768)) {
            printf("FAIL table entry %d\n", j); return 1;
        }
    }
    for (uint32_t b = 0x3f000000UL; b < 0x40000000UL; b++) check(b);
    long n = 0;
    uint32_t s = 1;
    for (uint32_t e = 0; e < 512; e++) for (int k = 0; k < 2000; k++, n++) { s = s * 1103515245u + 12345u; check(e << 23 | (k < 3 ? (uint32_t)k : (s >> 5) & 0x7fffff)); }
    printf("fast_sqrt model: every mantissa x both exponent parities and %ld others: %ld wrong (estimate -1 / 0 / +1: %ld / %ld / %ld)\n",
           n, bad, n_down, n_keep, n_up);
    if (argc > 1 && !strcmp(argv[1], "all")) {
        for (uint32_t b = 0; b < 0x80000000UL; b++) check(b);
        printf("fast_sqrt model: all 2^31 non-negative floats: %ld wrong\n", bad);
    }
    return bad != 0;
}
