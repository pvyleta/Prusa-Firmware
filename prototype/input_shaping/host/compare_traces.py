#!/usr/bin/env python3
"""Checks that the AVR (simavr) step trace is the same motion as the host trace: same steps in
the same order, on the same 1/16 ms event grid."""
import sys, numpy as np
h = np.loadtxt(sys.argv[1], delimiter=',')
a = np.loadtxt(sys.argv[2], delimiter=',')
if len(h) != len(a):
    print('DIFFERENT step count: host %d avr %d' % (len(h), len(a))); sys.exit(1)
ev = (a[:, 0] - a[0, 0]) / 1000.0            # 1000 CPU cycles = one event period
he = h[:, 0] - h[0, 0]
same_steps = np.array_equal(h[:, 1:], a[:, 1:])
drift = ev - he
print('steps: %d, identical axis/direction sequence: %s' % (len(h), same_steps))
print('timing vs host on the event grid: max deviation %.3f events (%.1f us), slipped ticks: %d'
      % (np.abs(drift - np.round(drift)).max(), np.abs(drift - np.round(drift)).max() * 62.5, int(round(drift.max()))))
sys.exit(0 if same_steps and round(drift.max()) == 0 and round(drift.min()) == 0 else 1)
