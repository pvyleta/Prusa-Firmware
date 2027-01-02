#!/usr/bin/env python3
"""Step timing error of Y in tests/tone_y.gcode, with the tone cancelling shift taken out.

For each constant speed pass the step times are fitted with straight motion plus a shift
a1*sin(k*2pi/32 + p1) + a2*sin(k*4pi/32 + p2) (k = step number: one electrical period is 32 steps
at 8 microsteps), which is what M594 asks for. What is left over is the timing error of the
stepper itself, as a position error in 1/1000 step. Its spectrum shows the tones it makes.

usage: tone.py run_dir [run_dir ...]   (run dirs of mk404/run.sh)"""
import sys, os
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vcd_tool import load

def passes(ts):
    cut = np.where(np.diff(ts) > 0.15)[0]
    b = np.concatenate([[0], cut + 1]); e = np.concatenate([cut + 1, [len(ts)]])
    return [(b[i], e[i]) for i in range(len(b)) if e[i] - b[i] > 500]

def analyse(ts):
    n = len(ts); c = ts[int(n * 0.15):int(n * 0.85)]
    k = np.arange(len(c), dtype=float)
    # position (steps) as a function of time: k = v*t + b - s(k); fit in the k domain
    cols = [c, np.ones_like(c)]
    for h in (1, 2):
        cols += [np.sin(h * 2 * np.pi * k / 32), np.cos(h * 2 * np.pi * k / 32)]
    M = np.array(cols).T
    coef, *_ = np.linalg.lstsq(M, k, rcond=None)
    rate = coef[0]
    a1 = np.hypot(coef[2], coef[3]); a2 = np.hypot(coef[4], coef[5])
    e = k - M @ coef                       # position error in steps, one sample per step
    w = np.hanning(len(e)); S = np.abs(np.fft.rfft(e * w)) * 2 / w.sum()
    f = np.fft.rfftfreq(len(e), 1 / rate)
    # S has the height of single peaks; a sum over the Hann window's bins counts 1.5 times the power
    band = (f > 40) & (f < 2000)
    top = np.argsort(np.where(band, S, 0))[-3:][::-1]
    return dict(rate=rate, a1=a1 * 1000, a2=a2 * 1000, rms=e.std() * 1000,
                band=np.sqrt((S[band] ** 2).sum() / 2 / 1.5) * 1000,
                tones=', '.join('%.0f Hz %.1f' % (f[i], S[i] * 1000) for i in top))

for d in sys.argv[1:]:
    run = load(os.path.join(d, 'Prusa_MK3S_VCD.vcd'))
    ts = run['Y'][0]
    print('== %s' % os.path.basename(d.rstrip('/')))
    for b, e in passes(ts):
        r = analyse(ts[b:e])
        print('  %5.0f steps/s: shift 1x %5.1f 2x %5.1f | timing error rms %5.1f, 40 Hz-2 kHz %5.1f, biggest: %s'
              % (r['rate'], r['a1'], r['a2'], r['rms'], r['band'], r['tones']))
