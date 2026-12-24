// strtol() for G-code numbers: base 10 or 16 only, errno is not set. See cmdqueue.h.
#include <stdint.h>

long parse_long(const char* nptr, char** endptr, uint8_t base);

static uint8_t digit(char ch)
{
	uint8_t c = ch - '0';
	if (c > 9) {
		c = (ch | 0x20) - 'a';
		if (c > 25) return 255;
		c += 10;
	}
	return c;
}

long parse_long(const char* nptr, char** endptr, uint8_t base)
{
	const char* const start = nptr;
	const char* first;
	uint32_t v = 0; // the long of the AVR; fixed width so that the test on the PC wraps as the firmware does
	uint8_t neg = 0;
	uint8_t over = 0;
	uint8_t c;

	while (*nptr == ' ' || (uint8_t)(*nptr - '\t') < 5) nptr++; // as isspace()
	if (*nptr == '-') { neg = 1; nptr++; }
	else if (*nptr == '+') nptr++;
	// "0x" is a prefix only in front of a hex digit; otherwise the number is the "0"
	if (base == 16 && nptr[0] == '0' && (nptr[1] | 0x20) == 'x' && digit(nptr[2]) < 16) nptr += 2;
	first = nptr;
	for (;; nptr++) {
		c = digit(*nptr);
		if (c >= base) break;
		// the next digit would not fit 32 bits: out of range, the rest of the digits are still read
		if (v > 0x0FFFFFFFUL) over = 1;
		v = v * base + c;
	}
	// no digit: nothing was read, not even the white space and the sign (callers test for that)
	if (endptr) *endptr = (char*)(nptr == first ? start : nptr);
	// out of range: the nearest value, as strtol() (callers then refuse it by their own range checks)
	if (neg) return (over || v > 0x80000000UL) ? (long)INT32_MIN : (long)(int32_t)(0UL - v);
	return (over || v > 0x7FFFFFFFUL) ? (long)INT32_MAX : (long)v;
}
