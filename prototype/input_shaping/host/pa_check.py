#!/usr/bin/env python3
"""Pressure advance check on two host model traces of the same path, one with K = 0 and one
with K > 0 (sim_<path> with FTS_PA_K): the E position of the second minus the first must be
K times the E speed of the first, averaged with a triangle (fts_core.h, FTS_PA_HALF), and the
same net E steps.
usage: pa_check.py <k0.csv> <k.csv> <K in 1/10000 s> [half window in ticks]"""
import sys
import numpy as np

def e_pos(fn):
    t, a, d = [], [], []
    for line in open(fn):
        f = line.split(',')
        t.append(float(f[0])); a.append(int(f[1])); d.append(int(f[2]))
    t = np.array(t); a = np.array(a); d = np.array(d)
    m = a == 3
    ticks = (t[m] // 16).astype(int)          # 1 ms ticks
    n = int(t.max() // 16) + 2 if len(t) else 1
    pos = np.zeros(n)
    np.add.at(pos, ticks, d[m])
    return np.cumsum(pos)

p0, p1 = e_pos(sys.argv[1]), e_pos(sys.argv[2])
k = int(sys.argv[3]) / 10000.0 * 1000.0       # K in ticks
half = int(sys.argv[4]) if len(sys.argv) > 4 else 20
n = max(len(p0), len(p1))
p0 = np.pad(p0, (0, n - len(p0)), 'edge'); p1 = np.pad(p1, (0, n - len(p1)), 'edge')
v = np.diff(p0, prepend=0.0)                  # E steps per tick, K = 0
v[v < 0] = 0                                  # retracts get no advance
tri = half - np.abs(np.arange(-half + 1, half))   # Bartlett window, weights sum to half^2
w = np.convolve(v, tri / tri.sum(), mode='same')
want = k * w
got = p1 - p0
err = got - want
print('net E: K=0 %d, K>0 %d steps; advance max %.1f steps (expected %.1f); '
      'deviation from K * averaged speed: rms %.2f, max %.2f steps'
      % (p0[-1], p1[-1], got.max(), want.max(), np.sqrt(np.mean(err ** 2)), np.abs(err).max()))
sys.exit(0 if p0[-1] == p1[-1] else 1)
