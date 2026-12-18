#!/usr/bin/env python3
"""Analysis helpers for the step traces written by the host harness (time in 1/16 ms, axis, dir)."""
import numpy as np
from scipy import signal

FS = 16000.0
SPM = [100.0, 100.0, 400.0, 280.0]

def load(path, axis):
    d = np.loadtxt(path, delimiter=',', ndmin=2)
    n = int(d[:, 0].max()) + 2 if len(d) else 2
    inc = np.zeros(n)
    m = d[:, 1] == axis
    np.add.at(inc, d[m, 0].astype(int), d[m, 2])
    return np.cumsum(inc) / SPM[axis]          # position in mm on the 16 kHz grid

def resonator(pos, f0, zeta=0.1, tail=0.4):
    """Response of a mass on a spring (natural frequency f0) whose base follows pos."""
    w = 2 * np.pi * f0
    sysd = signal.cont2discrete(([w * w], [1, 2 * zeta * w, w * w]), 1 / FS, method='zoh')
    u = np.concatenate([pos, np.full(int(tail * FS), pos[-1])])
    y = signal.lfilter(sysd[0].ravel(), sysd[1], u)
    return u, y

def residual(pos, f0, zeta=0.1):
    """Peak deviation of the mass from the commanded position after the move has ended."""
    u, y = resonator(pos, f0, zeta)
    end = len(pos)
    return np.abs(y[end:] - u[end:]).max()

def theory(taps, f, zeta=0.1):
    """Residual vibration ratio of a tap set (list of (weight, delay_ms)) at resonance f."""
    w0 = 2 * np.pi * f; wd = w0 * np.sqrt(1 - zeta**2)
    A = np.array([t[0] for t in taps], float); A /= A.sum()
    T = np.array([t[1] for t in taps], float) * 1e-3
    C = (A * np.exp(zeta * w0 * T) * np.cos(wd * T)).sum()
    S = (A * np.exp(zeta * w0 * T) * np.sin(wd * T)).sum()
    return np.exp(-zeta * w0 * T.max()) * np.hypot(C, S)
