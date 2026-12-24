// Firmware/printf_small.c against avr-libc's float vfprintf() in simavr: every conversion the firmware
// uses, with integers, texts and floats. Prints "D <format>|<small>|<library>" for each difference,
// then the counts and DONE. check.py decides which differences are allowed (%f: one unit in the last
// decimal).
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int small_vfprintf(FILE* stream, const char* fmt, va_list ap);

static int uput(char c, FILE* f) { (void)f; while (!(UCSR0A & (1 << UDRE0))); UDR0 = c; return 0; }
static FILE out;

static char sbuf[48];
static uint8_t slen;
static int sput(char c, FILE* f) { (void)f; if (slen < sizeof(sbuf) - 1) sbuf[slen++] = c; return 0; }
static FILE sfile;

static char lbuf[48];
static uint32_t ncase, ndiff;

// one format (in flash) with its arguments through both
static void both(const char* fmt, ...)
{
    va_list ap;
    slen = 0;
    sfile.flags |= __SPGM;
    va_start(ap, fmt);
    const int rs = small_vfprintf(&sfile, fmt, ap);
    va_end(ap);
    sbuf[slen] = 0;
    va_start(ap, fmt);
    const int rl = vsnprintf_P(lbuf, sizeof(lbuf), fmt, ap);
    va_end(ap);
    ++ncase;
    if (strcmp(sbuf, lbuf) || rs != rl) {
        ++ndiff;
        fprintf_P(&out, PSTR("D %S|%s|%s|%d %d\n"), fmt, sbuf, lbuf, rs, rl);
    }
}

static uint32_t rng = 2463534242UL;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

#define P(s) PSTR(s)
int main(void)
{
    UCSR0B = (1 << TXEN0);
    fdev_setup_stream(&out, uput, NULL, _FDEV_SETUP_WRITE);
    fdev_setup_stream(&sfile, sput, NULL, _FDEV_SETUP_WRITE);

    // integers: every int format of the firmware
    static const int iv[] PROGMEM = {0, 1, -1, 9, 10, 99, 100, 255, 256, 4095, 12345, 32767, -32768, -1000, -7};
    static const char i0[] PROGMEM = "%d"; static const char i1[] PROGMEM = "%i"; static const char i2[] PROGMEM = "%u";
    static const char i3[] PROGMEM = "%x"; static const char i4[] PROGMEM = "%X"; static const char i5[] PROGMEM = "%04x";
    static const char i6[] PROGMEM = "%02x"; static const char i7[] PROGMEM = "%3d"; static const char i8[] PROGMEM = "%2d";
    static const char i9[] PROGMEM = "%4d"; static const char i10[] PROGMEM = "%-3d"; static const char i11[] PROGMEM = "%08x";
    static const char i12[] PROGMEM = "%02d"; static const char i13[] PROGMEM = "%3u"; static const char i14[] PROGMEM = "%hhd";
    static const char i15[] PROGMEM = "%6d"; static const char i16[] PROGMEM = "%05x"; static const char i17[] PROGMEM = "%02u";
    static const char i18[] PROGMEM = "%-5d"; static const char i19[] PROGMEM = "%hu"; static const char i20[] PROGMEM = "%2u";
    static const char i21[] PROGMEM = "%03d"; static const char i22[] PROGMEM = "%02X"; static const char i23[] PROGMEM = "%-d";
    static const char i24[] PROGMEM = "a%db%%c%cd"; static const char i25[] PROGMEM = "%+d"; static const char i26[] PROGMEM = "%#x";
    static const char* const ifmt[] PROGMEM = {i0, i1, i2, i3, i4, i5, i6, i7, i8, i9, i10, i11, i12, i13, i14, i15, i16, i17,
        i18, i19, i20, i21, i22, i23, i24, i25, i26};
    for (uint8_t f = 0; f < sizeof(ifmt) / sizeof(ifmt[0]); ++f)
        for (uint8_t v = 0; v < sizeof(iv) / sizeof(iv[0]); ++v)
            both((const char*)pgm_read_ptr(ifmt + f), (int)pgm_read_word(iv + v), 'q');

    // longs
    static const long lv[] PROGMEM = {0, 1, -1, 65535, 65536, 1000000, -1000000, 2147483647L, -2147483647L - 1, 305419896L};
    static const char l0[] PROGMEM = "%lu"; static const char l1[] PROGMEM = "%ld"; static const char l2[] PROGMEM = "%08lx";
    static const char l3[] PROGMEM = "%lx"; static const char l4[] PROGMEM = "%10ld"; static const char l5[] PROGMEM = "%08lX";
    static const char l6[] PROGMEM = "%04lx"; static const char l7[] PROGMEM = "%#lx"; static const char l8[] PROGMEM = "%li";
    static const char* const lfmt[] PROGMEM = {l0, l1, l2, l3, l4, l5, l6, l7, l8};
    for (uint8_t f = 0; f < sizeof(lfmt) / sizeof(lfmt[0]); ++f)
        for (uint8_t v = 0; v < sizeof(lv) / sizeof(lv[0]); ++v)
            both((const char*)pgm_read_ptr(lfmt + f), (long)pgm_read_dword(lv + v));

    // texts in RAM and in flash
    static const char t0[] PROGMEM = ""; static const char t1[] PROGMEM = "a"; static const char t2[] PROGMEM = "Prusa i3";
    static const char t3[] PROGMEM = "a text of more than twenty characters";
    static const char* const tv[] PROGMEM = {t0, t1, t2, t3};
    static const char s0[] PROGMEM = "[%s]"; static const char s1[] PROGMEM = "[%-16.16s]"; static const char s2[] PROGMEM = "[%.7s]";
    static const char s3[] PROGMEM = "[%-14.14s]"; static const char s4[] PROGMEM = "[%6.6s]"; static const char s5[] PROGMEM = "[%.20s]";
    static const char s6[] PROGMEM = "[%-7s]"; static const char s7[] PROGMEM = "[%-9.9s]"; static const char s8[] PROGMEM = "[%.10s]";
    static const char* const sfmt[] PROGMEM = {s0, s1, s2, s3, s4, s5, s6, s7, s8};
    static const char p0[] PROGMEM = "[%S]"; static const char p1[] PROGMEM = "[%3S]"; static const char p2[] PROGMEM = "[%20.20S]";
    static const char p3[] PROGMEM = "[%-20.20S]"; static const char p4[] PROGMEM = "[%.3S]";
    static const char* const pfmt[] PROGMEM = {p0, p1, p2, p3, p4};
    for (uint8_t v = 0; v < 4; ++v) {
        char ram[40];
        strcpy_P(ram, (const char*)pgm_read_ptr(tv + v));
        for (uint8_t f = 0; f < sizeof(sfmt) / sizeof(sfmt[0]); ++f) both((const char*)pgm_read_ptr(sfmt + f), ram);
        for (uint8_t f = 0; f < sizeof(pfmt) / sizeof(pfmt[0]); ++f)
            both((const char*)pgm_read_ptr(pfmt + f), (const char*)pgm_read_ptr(tv + v));
    }

    // floats: every float format of the firmware
    static const char f0[] PROGMEM = "%.2f"; static const char f1[] PROGMEM = "%f"; static const char f2[] PROGMEM = "%.3f";
    static const char f3[] PROGMEM = "%.1f"; static const char f4[] PROGMEM = "%-.3f"; static const char f5[] PROGMEM = "%.4f";
    static const char f6[] PROGMEM = "%4.2f"; static const char f7[] PROGMEM = "%3.2f"; static const char f8[] PROGMEM = "%.5f";
    static const char f9[] PROGMEM = "%-.1f"; static const char f10[] PROGMEM = "%6.2f"; static const char f11[] PROGMEM = "%4.1f";
    static const char f12[] PROGMEM = "%18.2f"; static const char f13[] PROGMEM = "%.0f"; static const char f14[] PROGMEM = "%+1.3f";
    static const char f15[] PROGMEM = "%3.1f"; static const char f16[] PROGMEM = "%17.2f"; static const char f17[] PROGMEM = "%+8.1f";
    static const char f18[] PROGMEM = "%+5.3f";
    static const char* const ffmt[] PROGMEM = {f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14, f15, f16, f17, f18};
    static const float fv[] PROGMEM = {0.f, -0.f, 1.f, -1.f, 0.5f, 0.05f, 0.005f, 0.125f, 0.25f, 0.999f, 0.9999f, 9.995f, 99.99f,
        -0.001f, -0.0001f, 123.456f, 250.f, 210.f, 0.4f, 1.8f, 100.f, 12000.f, 3.14159265f, 1e-7f, 65535.f, 1e6f, 0.045f, 280.f};
    for (uint8_t f = 0; f < sizeof(ffmt) / sizeof(ffmt[0]); ++f) {
        const char* fmt = (const char*)pgm_read_ptr(ffmt + f);
        for (uint8_t v = 0; v < sizeof(fv) / sizeof(fv[0]); ++v) both(fmt, (double)pgm_read_float(fv + v));
        // random values of the sizes the firmware prints: up to 1000 with all the decimals, up to 100000 coarser
        for (uint16_t k = 0; k < FLOAT_RANDOM; ++k) {
            const uint32_t r = rnd();
            float x = (float)(int32_t)r / 2147483648.f; // -1..1
            const uint8_t m = (r >> 3) & 7;
            x *= m == 0 ? 0.01f : m == 1 ? 0.5f : m == 2 ? 5.f : m == 3 ? 50.f : m == 4 ? 300.f : m == 5 ? 1000.f : m == 6 ? 20000.f : 100000.f;
            both(fmt, (double)x);
        }
    }
    fprintf_P(&out, PSTR("cases %lu differ %lu\nDONE\n"), ncase, ndiff);
    cli();
    for (;;) __asm__ volatile("sleep"); // simavr stops on sleep with interrupts off
}
