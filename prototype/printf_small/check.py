#!/usr/bin/env python3
"""Reads the output of test.c. Integers and texts must be the same as from avr-libc. %f may differ by one unit
of the last printed decimal (the value lies at or just below the middle between two steps), or behind the 7th significant digit, where the
library prints zeros and printf_small goes on with the digits of the float."""
import re, sys
from decimal import Decimal

lines = open(sys.argv[1], errors='replace').read().splitlines()
bad = tie = tail = 0
for l in lines:
    if not l.startswith('D '):
        continue
    fmt, small, lib, ret = l[2:].split('|')
    a, b = ret.split()
    ok = False
    m = re.fullmatch(r'%[-+0-9]*(?:\.(\d))?f', fmt)
    if m and a == b and len(small) == len(lib):
        try:
            x, y = Decimal(small.strip()), Decimal(lib.strip())
            unit = Decimal(1).scaleb(-int(m.group(1) if m.group(1) is not None else 6))
            if abs(x - y) <= unit:
                ok = True; tie += 1
            elif abs(x - y) <= abs(y) * Decimal('5e-7'):
                ok = True; tail += 1
        except ArithmeticError:
            pass
    if not ok:
        bad += 1
        if bad <= 10:
            print('FAIL', l)
total = [l for l in lines if l.startswith('cases ')]
if 'DONE' not in lines or not total:
    print('FAIL printf_small: the test did not finish'); sys.exit(1)
n = int(total[0].split()[1])
print('printf_small: %d cases, %d as avr-libc, %%f: %d differ by one unit of the last decimal, %d only behind the '
      '7th significant digit, %d wrong' % (n, n - tie - tail - bad, tie, tail, bad))
sys.exit(1 if bad else 0)
