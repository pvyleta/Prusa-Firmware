// Host test of Firmware/parse_long.c: the same value and end pointer as the C library's strtol()
// for base 10 and 16, also for texts that do not fit a 32-bit long (nearest value).
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

long parse_long(const char* nptr, char** endptr, uint8_t base);

static unsigned long n, bad;

static void check(const char* s, uint8_t base)
{
    char *e1, *e2;
    // the firmware's long has 32 bits
    long long ref = strtoll(s, &e1, base);
    if (ref > INT32_MAX) ref = INT32_MAX; // out of range: the nearest value
    if (ref < INT32_MIN) ref = INT32_MIN;
    const int32_t got = (int32_t)parse_long(s, &e2, base);
    ++n;
    if (got != (int32_t)ref || e1 != e2) {
        if (bad++ < 10) printf("FAIL \"%s\" base %d: %ld, end %d (strtol %lld, end %d)\n", s, base, (long)got, (int)(e2 - s), ref, (int)(e1 - s));
    }
}

int main(void)
{
    static const char* const fixed[] = {
        "0", "1", "-1", "+7", "  42", "\t-13 X5", "2147483647", "-2147483648", "123abc", "12.5", "7*33",
        "0x1F", "0X7f", "ff", "FFFF", "-10", "1f Y2", "12 34", "", "-", "x", "G1", "000123", "9g", "0x", "zz", " ", "  ;q", " -", "+ 5", "0xg", "-0x", " 0x1", "TMC 5 ",
        "2147483648", "-2147483649", "4294967296", "4294967297", "-4294967296", "99999999999999999999", "-99999999999999999999",
        "0x7fffffff", "0x80000000", "0xffffffff", "0x100000001", "-0x80000000", "-0x80000001", "123456789012",
    };
    for (unsigned i = 0; i < sizeof(fixed) / sizeof(fixed[0]); ++i) { check(fixed[i], 10); check(fixed[i], 16); }
    // random texts from the characters a G-code line can hold
    static const char set[] = "0123456789abcdefABCDEFxXgG+-. \t*";
    uint32_t r = 12345;
    char buf[24];
    for (unsigned long i = 0; i < 2000000UL; ++i) {
        r = r * 1664525UL + 1013904223UL;
        const unsigned len = 1 + (r >> 27) % 22;
        for (unsigned k = 0; k < len; ++k) {
            r = r * 1664525UL + 1013904223UL;
            // mostly digits, so that long numbers are common
            buf[k] = (r >> 30) ? set[(r >> 16) % 10] : set[(r >> 16) % (sizeof(set) - 1)];
        }
        buf[len] = 0;
        check(buf, 10); check(buf, 16);
    }
    printf("parse_long: %lu texts as strtol(), %lu differ\n", n, bad);
    return bad != 0;
}
