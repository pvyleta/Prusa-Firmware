// strtol() for G-code numbers: base 10 or 16, no overflow check. See cmdqueue.h.
#include <stdint.h>

long parse_long(const char* nptr, char** endptr, uint8_t base);

long parse_long(const char* nptr, char** endptr, uint8_t base)
{
	unsigned long v = 0;
	unsigned char neg = 0;
	unsigned char c;

	while (*nptr == ' ' || (unsigned char)(*nptr - '\t') < 5) nptr++; // as isspace()
	if (*nptr == '-') { neg = 1; nptr++; }
	else if (*nptr == '+') nptr++;
	if (base == 16 && nptr[0] == '0' && (nptr[1] | 0x20) == 'x') nptr += 2;
	for (;; nptr++) {
		c = *nptr - '0';
		if (c > 9) {
			c = (*nptr | 0x20) - 'a';
			if (c > 25) break;
			c += 10;
		}
		if (c >= base) break;
		v = v * base + c;
	}
	if (endptr) *endptr = (char*)nptr;
	return neg ? -(long)v : (long)v;
}
