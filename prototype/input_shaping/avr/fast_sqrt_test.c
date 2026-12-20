// Firmware/fast_sqrt.c in simavr against avr-libc's sqrt(): bit for bit, and cycles per call.
// Default: every 61st mantissa with both exponent parities, plus all 512 sign/exponent values with
// 400 mantissas each (a few seconds). -DFAST_SQRT_ALL: every mantissa (2^24 calls, about 2 minutes).
#include <stdint.h>
#include <math.h>
#include <avr/io.h>
#include "fast_sqrt.h"
#define CON (*(volatile uint8_t *)0x3E)
static void pc(char c) { CON = c; }
static void ps(const char *s) { while (*s) pc(*s++); }
static void px(uint32_t v) { for (int8_t i = 28; i >= 0; i -= 4) pc("0123456789abcdef"[(v >> i) & 15]); }
static void pu(uint32_t v) { char b[11]; int8_t n = 0; do { b[n++] = '0' + v % 10; v /= 10; } while (v); while (n) pc(b[--n]); }
typedef union { float f; uint32_t u; } fu;
static uint32_t bad, n;
static void check(uint32_t b)
{
    fu x = {.u = b}, r1, r2;
    r1.f = fast_sqrt(x.f); r2.f = sqrt(x.f); n++;
    if (r1.u != r2.u && !(r1.f != r1.f && r2.f != r2.f)) { if (bad++ < 5) { ps("bad "); px(b); pc(' '); px(r1.u); pc(' '); px(r2.u); pc('\n'); } }
}
__attribute__((noinline)) static uint16_t cyc_fast(float x) { uint16_t t0 = TCNT1; volatile float r = fast_sqrt(x); uint16_t t1 = TCNT1; (void)r; return t1 - t0; }
__attribute__((noinline)) static uint16_t cyc_libc(float x) { uint16_t t0 = TCNT1; volatile float r = sqrt(x); uint16_t t1 = TCNT1; (void)r; return t1 - t0; }
__attribute__((noinline)) static uint16_t cyc_none(float x) { uint16_t t0 = TCNT1; volatile float r = x; uint16_t t1 = TCNT1; (void)r; return t1 - t0; }
int main(void)
{
    TCCR1B = 1; // timer 1 at the CPU clock
#ifdef FAST_SQRT_ALL
    const uint32_t step = 1;
#else
    const uint32_t step = 61; // odd, so that every low bit pattern comes up
#endif
    for (uint32_t b = 0x3f000000UL; b < 0x40000000UL; b += step) check(b);
    uint32_t s = 12345;
    for (uint16_t e = 0; e < 512; e++) for (uint16_t k = 0; k < 400; k++) {
        s = s * 1103515245UL + 12345UL;
        check((uint32_t)e << 23 | (k < 3 ? k : (s >> 7) & 0x7fffffUL));
    }
    ps("fast_sqrt = avr-libc sqrt: "); pu(n); ps(" values, "); pu(bad); ps(" wrong\n");
    uint32_t cf = 0, cl = 0, c0 = 0, mf = 0, ml = 0;
    for (uint16_t k = 0; k < 4096; k++) {
        s = s * 1103515245UL + 12345UL;
        fu x = {.u = 0x3a000000UL + (s >> 6)};
        uint16_t a = cyc_fast(x.f), b = cyc_libc(x.f), c = cyc_none(x.f);
        cf += a - c; cl += b - c; c0 += c;
        if (a - c > mf) mf = a - c;
        if (b - c > ml) ml = b - c;
    }
    ps("cycles per call with call and return: fast_sqrt mean "); pu(cf / 4096); ps(" max "); pu(mf);
    ps(", avr-libc sqrt mean "); pu(cl / 4096); ps(" max "); pu(ml); pc('\n');
    pc(bad ? 'F' : 'P'); pc('\n');
    pc(4);
    for (;;);
}
