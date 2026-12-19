#!/usr/bin/env python3
"""FTS_FINE: compares the AVR (simavr) step trace with the host model's exact step times.
Same steps per axis in the same order, and how far each AVR step is from its exact time.
Steps on the grid (host column 4 = 1: axis at FTS_FINE_FAST or faster) are not timed and are left
out of the timing figures."""
import sys, numpy as np
def load(path):
    # 3 or 4 columns (time, axis, direction[, on the grid]); a missing 4th column is 0
    rows = [list(map(float, l.split(','))) for l in open(path) if l.strip()]
    return np.array([r + [0.0] * (4 - len(r)) for r in rows])
h = load(sys.argv[1])
a = load(sys.argv[2])
ok = True
lim = float(sys.argv[3]) if len(sys.argv) > 3 else 4.0
for ax in range(4):
    hh = h[h[:, 1] == ax]; aa = a[a[:, 1] == ax]
    if len(hh) != len(aa):
        print('axis %d: DIFFERENT step count: host %d avr %d' % (ax, len(hh), len(aa))); ok = False; continue
    if not len(hh): continue
    if not np.array_equal(hh[:, 2], aa[:, 2]):
        print('axis %d: different directions' % ax); ok = False
    if ax >= 2: continue
    th = hh[:, 0] * 62.5               # us
    ta = aa[:, 0] / 16.0               # us
    d = ta - th
    # steps of a burst (more than one per slot) are not timed one by one: leave them out
    single = hh[:, 3] == 0
    single[1:] &= np.diff(th) > 0.01
    single[:-1] &= np.diff(th) > 0.01
    if not single.any():
        print('axis %d: %d steps, none timed' % (ax, len(th))); continue
    d -= np.median(d[single])          # constant latency
    ds = d[single]
    bad = np.abs(ds) > lim
    print('axis %d: %d steps (%d timed), timing vs exact: rms %.2f us, max %.1f us, %.2f %% beyond %.0f us'
          % (ax, len(th), single.sum(), np.sqrt(np.mean(ds ** 2)), np.abs(ds).max(), 100.0 * bad.mean(), lim))
sys.exit(0 if ok else 1)
