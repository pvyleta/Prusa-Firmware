#!/usr/bin/env python3
"""Compares the heater pin of two bed PWM runs (pinrun output): per 1 s stretch of fixed duty, the
time the pin is high and the number of pulses shorter than 8 cycles (switching
artefacts) must match the reference. The faster interrupt writes the timer registers a few cycles
earlier, so edges may drift by a few cycles per PWM cycle; the duty may not change."""
import sys
def load(f):
    e, end = [], None
    for l in open(f):
        if l.startswith('END'): end = int(l.split()[1]); continue
        if not l[0].isdigit(): continue  # simavr's own messages
        t, v = map(int, l.split())
        if not e or e[-1][1] != v: e.append((t, v))
    return e, end
def stretch_stats(e, end, n=16, W=16000000):
    on, short = [0] * n, [0] * n
    for i, (t, v) in enumerate(e):
        t1 = e[i + 1][0] if i + 1 < len(e) else end
        if t1 - t < 8: short[min(t // W, n - 1)] += 1
        if v != 1: continue
        while t < t1:
            w = t // W
            if w >= n: break
            seg = min(t1, (w + 1) * W) - t; on[w] += seg; t += seg
    return [100.0 * x / W for x in on], short
(ra, ea), (rb, eb) = load(sys.argv[1]), load(sys.argv[2])
da, sa = stretch_stats(ra, ea); db, sb = stretch_stats(rb, eb)
ok = True
# pinrun or the PWM setup broken for both builds: two empty recordings would match each other
if da[4] < 40:  # stretch 4 of main.cpp: duty 64 of 127
    print('FAIL bed PWM: pin high only %.2f %% in stretch 4 (duty 64) of the reference, recording is broken' % da[4])
    ok = False
for i, (x, y, p, q) in enumerate(zip(da, db, sa, sb)):
    # the first PWM cycle of a stretch can start a little earlier or later: allow 0.5 % of a second
    bad = abs(x - y) > 0.5 or q > p
    ok &= not bad
    print('stretch %2d: pin high %6.2f %% (reference %6.2f %%), short pulses %3d (reference %3d)%s' % (i, y, x, q, p, '  FAIL' if bad else ''))
print('bed PWM: pin high time as reference in every stretch' if ok else 'FAIL bed PWM')
sys.exit(0 if ok else 1)
