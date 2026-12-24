// strtol() for G-code numbers: base 10 or 16, no overflow check. See cmdqueue.h.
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
	unsigned long v = 0;
	uint8_t neg = 0;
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
		v = v * base + c;
	}
	// no digit: nothing was read, not even the white space and the sign (callers test for that)
	if (endptr) *endptr = (char*)(nptr == first ? start : nptr);
	return (long)(neg ? 0UL - v : v);
}
