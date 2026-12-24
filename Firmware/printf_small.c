// vfprintf() for what the firmware prints, in place of avr-libc's float version (about 1.3 KB less flash).
// All of printf_P(), sprintf_P(), vsnprintf_P(), fprintf_P()... of the library end up here.
// A format in flash can also be a text in the external flash (XSTR() in language.h).
//
// Conversions: %d %i %u %x %X %c %s %S (text in flash) %f %%, with the flags - + 0 #, a width, a
// precision for %s, %S (longest text) and %f (decimals, default 6, at most 9), and the sizes l, h, hh.
// Not here, and not used by the firmware: %e %g %o %p %n, '*' and the space flag, a precision for integers.
// %f: correct to the last printed decimal while the value has that many valid digits (a float has 7);
// a value of 4294967040 or more prints as "ovf".
#include <stdio.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <avr/pgmspace.h>

#ifndef PRINTF_SMALL_NAME
#define PRINTF_SMALL_NAME vfprintf // the test builds it under another name, next to the library's
#include "language.h" // flash_rd(): a format in flash can be one of XSTR(), in the external flash
#else
#define flash_rd(p) ((char)pgm_read_byte(p))
#endif

#define FL_LEFT 0x01 // '-'
#define FL_ZERO 0x02 // '0'
#define FL_PLUS 0x04 // '+'
#define FL_ALT 0x08  // '#'
#define FL_LONG 0x10 // 'l'
#define FL_PREC 0x20 // a precision was given
#define FL_PGM 0x40  // the text to print is in flash
#define FL_REV 0x80  // the text to print is a number in buf, last character first

// avr-libc's fast digits (its own printf uses it): the digits of val, lowest first, from str on; returns their end.
// base 10 or 16, plus 0x200 for capital hex digits.
extern char* __ultoa_invert(unsigned long val, char* str, int base);

int PRINTF_SMALL_NAME(FILE* stream, const char* fmt, va_list ap)
{
    char buf[20]; // 10 digits, '.', 9 decimals: a number is written here lowest digit first
    stream->len = 0;
    for (;;) {
#define NEXT() ((stream->flags & __SPGM) ? flash_rd(fmt++) : *fmt++)
        char c = NEXT();
        if (!c) break;
        if (c != '%') { putc(c, stream); continue; }

        uint8_t flags = 0, width = 0, prec = 0;
        for (;;) {
            c = NEXT();
            if (c == '-') flags |= FL_LEFT;
            else if (c == '+') flags |= FL_PLUS;
            else if (c == '#') flags |= FL_ALT;
            else if (c == '0' && !width && !(flags & FL_PREC)) flags |= FL_ZERO;
            else if (c == '.') flags |= FL_PREC;
            else if (c == 'l') flags |= FL_LONG;
            else if (c == 'h') { }
            else if ((uint8_t)(c - '0') < 10) {
                if (flags & FL_PREC) prec = prec * 10 + (c - '0');
                else width = width * 10 + (c - '0');
            }
            else break;
        }
        if (!c) break;

        char sign = 0;         // '-', '+' or 'x' (for "0x") in front of a number
        const char* s = buf;   // what to print
        uint8_t len;
        if (c == 's' || c == 'S') {
            s = va_arg(ap, const char*);
            const size_t max = (flags & FL_PREC) ? prec : 255;
            if (c == 'S') { flags |= FL_PGM; len = strnlen_P(s, max); }
            else len = strnlen(s, max);
            flags &= ~FL_ZERO;
        } else if (c == 'f') {
            float x = va_arg(ap, double);
            if (signbit(x)) { sign = '-'; x = -x; }
            else if (flags & FL_PLUS) sign = '+';
            if (!(flags & FL_PREC)) prec = 6;
            if (prec > 9) prec = 9;
            if (!(x < 4294967040.f)) { // also not a number
                flags = (flags & ~FL_ZERO) | FL_PGM;
                s = isnan(x) ? PSTR("nan") : isinf(x) ? PSTR("inf") : PSTR("ovf");
                len = 3;
            } else {
                uint32_t whole = (uint32_t)x;
                uint32_t scale = 1;
                for (uint8_t i = prec; i; --i) scale *= 10;
                uint32_t part = (uint32_t)((x - whole) * scale + 0.5f);
                if (part >= scale) { part -= scale; ++whole; }
                char* p = buf;
                if (prec) {
                    p = __ultoa_invert(part, p, 10);
                    while (p < buf + prec) *p++ = '0';
                    *p++ = '.';
                }
                len = __ultoa_invert(whole, p, 10) - buf;
                flags |= FL_REV;
            }
        } else if (c == 'c') {
            buf[0] = va_arg(ap, int);
            s = buf; len = 1;
            flags &= ~FL_ZERO;
        } else if (c == 'd' || c == 'i' || c == 'u' || c == 'x' || c == 'X') {
            uint32_t v;
            if (c == 'd' || c == 'i') {
                const int32_t i = (flags & FL_LONG) ? va_arg(ap, long) : va_arg(ap, int);
                v = i;
                if (i < 0) { sign = '-'; v = 0UL - v; }
                else if (flags & FL_PLUS) sign = '+';
            } else {
                v = (flags & FL_LONG) ? va_arg(ap, unsigned long) : va_arg(ap, unsigned int);
                if ((flags & FL_ALT) && c != 'u' && v) sign = c; // "0x" or "0X"
            }
            len = __ultoa_invert(v, buf, c == 'X' ? 16 | 0x200 : c == 'x' ? 16 : 10) - buf;
            flags |= FL_REV;
        } else {
            putc(c, stream); // "%%"; an unknown conversion prints its letter and does not take its argument
            continue;
        }

        // sign or "0x", then zeros or (in front of them, or behind the text with '-') spaces up to the width
        uint8_t used = len + (sign ? ((sign | 0x20) == 'x' ? 2 : 1) : 0);
        uint8_t pad = width > used ? width - used : 0;
        if (!(flags & (FL_LEFT | FL_ZERO))) for (; pad; --pad) putc(' ', stream);
        if ((sign | 0x20) == 'x') putc('0', stream);
        if (sign) putc(sign, stream);
        if (!(flags & FL_LEFT)) for (; pad; --pad) putc('0', stream);
        if (flags & FL_REV) while (len) putc(buf[--len], stream);
        for (; len; --len) putc((flags & FL_PGM) ? (char)pgm_read_byte(s++) : *s++, stream);
        for (; pad; --pad) putc(' ', stream);
    }
    return stream->len;
}
