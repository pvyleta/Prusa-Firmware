#!/usr/bin/env python3
"""FTS_FINE: compares the AVR (simavr) step trace with the host model's exact step times.
Same steps per axis in the same order, and how far each AVR step is from its exact time."""
import sys, numpy as np
h = np.loadtxt(sys.argv[1], delimiter=',')
a = np.loadtxt(sys.argv[2], delimiter=',')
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
    d -= np.median(d)                  # constant latency
    # steps of a burst (more than one per slot) are not timed one by one: leave them out
    single = np.ones(len(th), bool)
    single[1:] &= np.diff(th) > 0.01
    single[:-1] &= np.diff(th) > 0.01
    ds = d[single]
    bad = np.abs(ds) > lim
    print('axis %d: %d steps, timing vs exact: rms %.2f us, max %.1f us, %.2f %% beyond %.0f us'
          % (ax, len(th), np.sqrt(np.mean(ds ** 2)), np.abs(ds).max(), 100.0 * bad.mean(), lim))
sys.exit(0 if ok else 1)
