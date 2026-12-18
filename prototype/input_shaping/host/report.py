#!/usr/bin/env python3
"""Prints the shaper quality numbers used in the write-up.
1. Theory: residual vibration of the integer 1 ms taps vs the ideal (float) shaper.
2. Simulation: ringing of a 2nd order resonance after a fast move, from the step trace."""
import os, re, subprocess, sys
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
from analyze import load, residual, theory

NAMES = {0: 'none', 1: 'zv', 2: 'mzv', 3: 'zvd', 4: 'ei', 5: '2hump_ei', 6: '3hump_ei'}

def ideal(t, f, zeta=0.1):
    df = np.sqrt(1 - zeta**2); td = 1000 / (f * df); v = 0.05
    K = np.exp(-zeta * np.pi / df)
    if t == 1: A = [1, K]; T = [0, .5 * td]
    if t == 2:
        K = np.exp(-.75 * zeta * np.pi / df); a1 = 1 - 1 / np.sqrt(2)
        A = [a1, (np.sqrt(2) - 1) * K, a1 * K * K]; T = [0, .375 * td, .75 * td]
    if t == 3: A = [1, 2 * K, K * K]; T = [0, .5 * td, td]
    if t == 4: a1 = .25 * (1 + v); A = [a1, .5 * (1 - v) * K, a1 * K * K]; T = [0, .5 * td, td]
    if t == 5:
        V2 = v * v; X = (V2 * (np.sqrt(1 - V2) + 1))**(1 / 3); a1 = (3 * X * X + 2 * X + 3 * V2) / (16 * X); a2 = (.5 - a1) * K
        A = [a1, a2, a2 * K, a1 * K**3]; T = [0, .5 * td, td, 1.5 * td]
    if t == 6:
        a1 = .0625 * (1 + 3 * v + 2 * np.sqrt(2 * (v + 1) * v)); a2 = .25 * (1 - v) * K
        A = [a1, a2, (.5 * (1 + v) - 2 * a1) * K * K, a2 * K * K, a1 * K**4]; T = [0, .5 * td, td, 1.5 * td, 2 * td]
    return list(zip(A, T))

def run(t, f, out='/dev/null'):
    r = subprocess.run(['./out/sim_ring', str(t), str(f), '0', '0', out], capture_output=True, text=True)
    assert 'step counts exact' in r.stderr, r.stderr
    line = [l for l in r.stderr.splitlines() if l.startswith('taps[0]')][0]
    return [(int(a), int(b)) for a, b in re.findall(r'(\d+)@(\d+)', line)]

if __name__ == '__main__':
    rel = [0.7, 0.8, 0.9, 0.95, 1.0, 1.05, 1.1, 1.2, 1.3]
    for f0 in (57.0, 40.4):
        print('\nShaper tuned for %g Hz: vibration left over at a resonance of f, in %% (ideal float shaper / integer 1 ms taps)' % f0)
        print('%-9s' % 'f/f0' + ''.join('%12.2f' % r for r in rel))
        for t in range(1, 7):
            taps = run(t, f0)
            print('%-9s' % NAMES[t] + ''.join('%6.1f/%-5.1f' % (100 * theory(ideal(t, f0), f0 * x), 100 * theory(taps, f0 * x)) for x in rel))
    f0 = 57.0
    print('\nRinging amplitude in um after a 60 mm move at 150 mm/s and 2500 mm/s^2, shaper tuned for %g Hz' % f0)
    print('(from the actual step trace; about 1 to 3 um of this is the 10 um step size itself)')
    freqs = [40, 50, 54, 57, 60, 65, 70]
    print('%-9s' % 'f_res' + ''.join('%8d' % f for f in freqs))
    for t in NAMES:
        run(t, f0, 'out/report_ring.csv')
        pos = load('out/report_ring.csv', 0)
        print('%-9s' % NAMES[t] + ''.join('%8.1f' % (1000 * residual(pos, f)) for f in freqs))
