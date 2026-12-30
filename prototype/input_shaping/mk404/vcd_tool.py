#!/usr/bin/env python3
"""Reads the step/dir traces MK404 writes (VCD) and compares two runs of the same G-code.

usage: vcd_tool.py summary run.vcd
       vcd_tool.py compare reference.vcd other.vcd
       vcd_tool.py ringing run.vcd <axis X|Y> <resonance Hz>

Steps are counted on both edges of the step pin (the MK3S drivers run in double edge mode)."""
import sys, re
import numpy as np

AX = 'XYZE'
SPM = {'X': 100.0, 'Y': 100.0, 'Z': 400.0, 'E': 280.0}

def load(path, stops=None):
    """-> {axis: (times [s], signed steps)}; the sign is the level of the dir pin.
    stops: a dict that gets {axis: [times the stall output of its driver changed]} and 'panic': [times of the
    power panic warning], for the traces that have them."""
    ids, scale = {}, 1e-8
    if stops is not None: stops.update({a: [] for a in AX}, panic=[])
    steps = {a: ([], []) for a in AX}
    dirv = {a: 0 for a in AX}
    first_dir = {a: None for a in AX}
    t = 0.0
    with open(path, errors='replace') as f:
        for line in f:
            line = line.strip()
            if line.startswith('$timescale'):
                m = re.search(r'(\d+)\s*(ns|us|ms)', line)
                scale = int(m.group(1)) * {'ns': 1e-9, 'us': 1e-6, 'ms': 1e-3}[m.group(2)]
            elif line.startswith('$var'):
                p = line.split()
                m = re.match(r'([XYZE])_[<>]tmc2130\.(step|dir|diag)_', p[4])
                if m: ids[p[3]] = (m.group(1), m.group(2))
                elif p[4].startswith('Power') and 'Panic' in ''.join(p[4:]): ids[p[3]] = ('panic', 'panic')
            elif line.startswith('#'):
                t, before = int(line[1:]) * scale, t
                # a reset (power panic) starts the time stamps anew: lag() looks at the steps up to it,
                # so what the restarted firmware does to the stall outputs is no stop on purpose
                if t < before or t > 1e5: stops = None
            elif line and line[0] in '01' and line[1:] in ids:
                a, kind = ids[line[1:]]
                v = int(line[0])
                if kind in ('diag', 'panic'):
                    # a stall: either edge (the level depends on how the firmware has set the output up, and it
                    # sets it up anew around a homing move); the power panic warning is low
                    if stops is not None and (kind == 'diag' or v == 0): stops[a].append(t)
                elif kind == 'dir':
                    if first_dir[a] is None: first_dir[a] = (t, v)
                    dirv[a] = v
                else:
                    # the trace only holds changes, so every entry is an edge = one step
                    steps[a][0].append(t); steps[a][1].append(1 if dirv[a] else -1)
    out = {}
    for a in AX:
        ts, sg = np.array(steps[a][0]), np.array(steps[a][1], dtype=int)
        # The trace does not show the level of a dir pin until it changes for the first
        # time: before that it was the opposite of the first value seen.
        if first_dir[a] is not None and len(ts):
            sg[ts < first_dir[a][0]] = -1 if first_dir[a][1] else 1
        out[a] = (ts, sg)
    return out

def position(run, a, t):
    """Position of axis a in steps at the times t."""
    ts, sg = run[a]
    if len(ts) == 0: return np.zeros(len(t))
    cum = np.concatenate([[0], np.cumsum(sg)])
    return cum[np.searchsorted(ts, t, side='right')]

def span(run):
    ts = np.concatenate([run[a][0] for a in AX if len(run[a][0])])
    return ts.min(), ts.max()

def summary(run, name=''):
    t0, t1 = span(run)
    print('%s  motion from %.4f s to %.4f s (%.4f s)' % (name, t0, t1, t1 - t0))
    for a in AX:
        ts, sg = run[a]
        if len(ts) == 0:
            print('  %s: no steps' % a); continue
        dt = np.diff(ts)
        # highest rate over any 1 ms window
        win = np.searchsorted(ts, ts + 1e-3) - np.arange(len(ts))
        print('  %s: %6d steps, net %+6d (%+8.3f mm), peak %5.1f kHz over 1 ms, shortest gap %6.1f us'
              % (a, len(ts), sg.sum(), sg.sum() / SPM[a], float(win.max()), dt.min() * 1e6 if len(dt) else 0))

def compare(ref, oth):
    summary(ref, 'reference:'); summary(oth, 'other:    ')
    ok = True
    for a in AX:
        n0, n1 = ref[a][1].sum(), oth[a][1].sum()
        c0, c1 = len(ref[a][0]), len(oth[a][0])
        same = (n0 == n1) and (c0 == c1)
        ok &= same
        print('  %s: net steps %s (%d vs %d), step count %s (%d vs %d)'
              % (a, 'equal' if n0 == n1 else 'DIFFERENT', n0, n1, 'equal' if c0 == c1 else 'different', c0, c1))
    # XY path: the position after every X or Y step, against the same for the reference.
    def path(run):
        t = np.sort(np.concatenate([run['X'][0], run['Y'][0]]))
        return np.stack([position(run, 'X', t), position(run, 'Y', t)], 1)
    p0, p1 = path(ref), path(oth)
    from scipy.spatial import cKDTree
    d, _ = cKDTree(np.unique(p0, axis=0)).query(p1)
    print('  XY path: largest distance of the other run from the reference path: %.2f steps (%.0f um), mean %.2f'
          % (d.max(), d.max() * 10, d.mean()))
    tt0 = [0, span(ref)[1] - span(ref)[0]]; tt1 = [0, span(oth)[1] - span(oth)[0]]
    print('  duration: reference %.4f s, other %.4f s (%+.1f ms)' % (tt0[-1], tt1[-1], (tt1[-1] - tt0[-1]) * 1e3))
    return ok

def ringing(run, a, f0, zeta=0.1):
    """Peak deviation [um] of a mass on a spring at f0 after the last step of the trace."""
    from scipy import signal
    fs = 16000.0
    t0, t1 = span(run)
    t = np.arange(t0 - 0.01, t1 + 0.4, 1 / fs)
    pos = position(run, a, t) / SPM[a]
    w = 2 * np.pi * f0
    b, aa, _ = signal.cont2discrete(([w * w], [1, 2 * zeta * w, w * w]), 1 / fs, method='zoh')
    y = signal.lfilter(b.ravel(), aa, pos - pos[0]) + pos[0]
    end = np.searchsorted(t, t1)
    return np.abs(y[end:] - pos[end:]).max() * 1000.0

LAG_HZ, LAG_ZETA, LAG_FS = 70.0, 0.7, 8000.0

def lag(run, a):
    """How far a mass on a spring (LAG_HZ, damping LAG_ZETA, with no lag at steady speed) falls behind the
    commanded position of axis a: -> (times, |lag| in mm), or (None, None) without steps. A real motor follows
    its steps like this, and loses them when it is asked for a jump: a stop from 50 mm/s is 0.07 mm here, a
    burst of n steps is n steps. A trace with a reset in it (power panic) counts up to the reset."""
    from scipy import signal
    ts, sg = run[a]
    bad = np.nonzero((np.diff(ts) < 0) | (ts[1:] > 1e5))[0] if len(ts) > 1 else []
    if len(bad): ts, sg = ts[:bad[0] + 1], sg[:bad[0] + 1]
    if len(ts) < 2 or ts[0] > 1e5: return None, None
    # past the last step too: a burst or a stop at the end shows only there (not at a reset, which cuts the motion off)
    t = np.arange(ts[0] - 0.01, ts[-1] + (0 if len(bad) else 0.05), 1 / LAG_FS)
    pos = position({a: (ts, sg)}, a, t) / SPM[a]
    w = 2 * np.pi * LAG_HZ
    b, aa, _ = signal.cont2discrete(([2 * LAG_ZETA * w, w * w], [1, 2 * LAG_ZETA * w, w * w]), 1 / LAG_FS, method='zoh')
    return t, np.abs(signal.lfilter(b.ravel(), aa, pos - pos[0]) + pos[0] - pos)

def lag_events(run, a, limit, stops=(), after=0.06):
    """The stretches where the lag of axis a is over limit [mm]: -> (largest lag anywhere, [(lag, time, meant)]).
    meant: the stretch began within `after` seconds of one of the times in stops (a stall the driver reported,
    a power panic): the firmware stopped the motor on purpose."""
    t, d = lag(run, a)
    if t is None: return 0.0, []
    over = np.nonzero(d > limit)[0]
    ev = []
    if len(over):
        for g in np.split(over, np.nonzero(np.diff(t[over]) > 0.05)[0] + 1):
            i = g[d[g].argmax()]
            ev.append((float(d[i]), float(t[i]), any(-0.002 <= t[g[0]] - s <= after for s in stops)))
    return float(d.max()), ev

if __name__ == '__main__':
    cmd = sys.argv[1]
    if cmd == 'summary':
        summary(load(sys.argv[2]))
    elif cmd == 'compare':
        sys.exit(0 if compare(load(sys.argv[2]), load(sys.argv[3])) else 1)
    elif cmd == 'ringing':
        r = load(sys.argv[2])
        print('%.2f um' % ringing(r, sys.argv[3], float(sys.argv[4])))

def load_reset(path):
    """For a run with an AVR reset in it (power panic): the trace's time stamps go back to zero
    (after a stretch of garbage) at the reset. -> (before, panic): the steps before the reset as
    {axis: (times, signed steps)} with the signs as in load(), and the times the 'Power Panic'
    input went low."""
    ids, scale, t = {}, 1e-8, 0.0
    steps = {a: ([], []) for a in AX}
    dirv, first_dir, panic = {a: 0 for a in AX}, {}, []
    with open(path, errors='replace') as f:
        for line in f:
            line = line.strip()
            if not line: continue
            if line.startswith('$timescale'):
                m = re.search(r'(\d+)\s*(ns|us|ms)', line)
                scale = int(m.group(1)) * {'ns': 1e-9, 'us': 1e-6, 'ms': 1e-3}[m.group(2)]
            elif line.startswith('$var'):
                p = line.split()
                if 'Power Panic' in line: ids[p[3]] = ('P', 'pin')
                m = re.match(r'([XYZE])_<tmc2130\.(step|dir)_in', p[4])
                if m: ids[p[3]] = (m.group(1), m.group(2))
            elif line[0] == '#':
                nt = int(line[1:]) * scale
                if (nt < t or nt - t > 1000.0) and any(steps[a][0] for a in AX): break
                t = nt
            elif line[0] in '01' and line[1:] in ids:
                a, kind = ids[line[1:]]
                v = int(line[0])
                if kind == 'pin':
                    if v == 0: panic.append(t)
                elif kind == 'dir':
                    if a not in first_dir: first_dir[a] = (t, v)
                    dirv[a] = v
                else:
                    steps[a][0].append(t); steps[a][1].append(1 if dirv[a] else -1)
    out = {}
    for a in AX:
        ts, sg = np.array(steps[a][0]), np.array(steps[a][1], dtype=int)
        if a in first_dir and len(ts):
            sg[ts < first_dir[a][0]] = -1 if first_dir[a][1] else 1
        out[a] = (ts, sg)
    return out, panic
