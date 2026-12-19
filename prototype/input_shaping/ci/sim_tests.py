#!/usr/bin/env python3
"""Runs the whole firmware in the MK404 simulator, stock build against the FTS_STEPPER build,
and checks what can be checked without a printer:

  - every run finishes (no script time-out, final position reported);
  - FTS with no shaper (M593 T0) makes the same steps as stock: same count and net steps per
    axis, XY path within one step of the stock path;
  - FTS with MZV at the printer's 57 / 40.4 Hz ends at the same place (same net steps);
  - the ringing a fast single-axis move leaves on a 2nd order resonance is well below stock;
  - pressure advance (M900 K): with linear advance on, FTS makes the same net E steps as stock,
    and its E leads by K times the E speed (averaged over 40 ms), as stock LA 1.5 roughly does;
  - crash detection: a stalled X motor is detected, the printer recovers and keeps going;
  - power panic in an SD print at speed: the position saved to EEPROM is where the motors
    stopped (step trace), the print recovers on its own after the reset and ends where it should;
  - power panic, and a crash, on a curve of short moves: the print resumes from the move the
    motors were in (not from one the shaper has taken but not stepped yet), in its E frame;
  - motor currents and chopper config in EEPROM (the printer line's 0x0C0F and 0x0C18): stored
    values are applied, an out-of-range one and a blank EEPROM give the compile-time defaults;
  - stack: the deepest stack seen in any run leaves at least MIN_FREE bytes untouched;
  - size: flash fits the 248 KB application area.

usage: sim_tests.py --stock <stock .elf> [--fts <FTS .elf>] [--mk404 MK404] [--jobs N]
Without --fts (a branch without FTS_STEPPER, such as MK3) only the stock runs and checks are done.
The .hex is expected next to each .elf. MK404 must print 'STACK_MIN_SP 0x....' at exit
(prototype/input_shaping/ci/mk404-stack.patch). Writes Markdown to $GITHUB_STEP_SUMMARY if set.
Exit code 0 when every check passed."""
import argparse, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
MK = os.path.join(HERE, '..', 'mk404')
sys.path.insert(0, MK)
import numpy as np
import vcd_tool as V

RAMEND = 0x21FF
FLASH_LIMIT = 253952          # 256 KB minus the 8 KB bootloader
MIN_FREE = int(os.environ.get('MIN_FREE', 256))
MZV = 'M593 T2 X57 Y40.4'
RING_RATIO = 0.25             # shaped ringing must be below this fraction of stock
PA_K = 0.05                   # M900 K for the pressure advance runs
PA_HALF = 0.020               # half the averaging window of the FTS pressure advance (FTS_PA_HALF)

# name -> (build, test file, setup G-code)
RUNS = {
    'stock_print': ('stock', 'print.gcode', []),
    'fts0_print':  ('fts', 'print.gcode', ['M593 T0']),
    'fts_print':   ('fts', 'print.gcode', [MZV]),
    'stock_home':  ('stock', 'home_between.gcode', []),
    'fts0_home':   ('fts', 'home_between.gcode', ['M593 T0']),
    'fts_home':    ('fts', 'home_between.gcode', [MZV]),
    'stock_ringx': ('stock', 'ring_x.gcode', []),
    'fts_ringx':   ('fts', 'ring_x.gcode', [MZV]),
    'stock_ringy': ('stock', 'ring_y.gcode', []),
    'fts_ringy':   ('fts', 'ring_y.gcode', [MZV]),
    'stock_pa':    ('stock', 'print.gcode', ['M900 K%g' % PA_K]),
    'fts_pa':      ('fts', 'print.gcode', ['M900 K%g' % PA_K, MZV]),
    'stock_crash': ('stock', 'crash.txt', []),
    'fts_crash':   ('fts', 'crash.txt', [MZV]),
    'stock_pp':    ('stock', 'power_panic.txt', []),
    'fts_pp':      ('fts', 'power_panic.txt', [MZV]),
    'stock_pparc': ('stock', 'power_panic_arc.txt', []),
    'fts_pparc':   ('fts', 'power_panic_arc.txt', [MZV]),
    'stock_crarc': ('stock', 'crash_arc.txt', []),
    'fts_crarc':   ('fts', 'crash_arc.txt', [MZV]),
    'stock_tmcee': ('stock', 'tmc_eeprom.txt', []),
    'fts_tmcee':   ('fts', 'tmc_eeprom.txt', []),
    'stock_tmcff': ('stock', 'tmc_blank.txt', []),
    'fts_tmcff':   ('fts', 'tmc_blank.txt', []),
}
# A raw MK404 script prints tests/<script>.sd.gcode from the SD card, or the file named here.
SD_FILE = {'crash_arc.txt': 'power_panic_arc.sd.gcode'}

results = []   # (section, check, ok, detail)
symbols = {}   # build -> {RAM variable: address}, for {name} in a raw MK404 script
def check(section, name, ok, detail=''):
    results.append((section, name, bool(ok), detail))
    print('%s  %-10s %-45s %s' % ('PASS' if ok else 'FAIL', section, name, detail), flush=True)

def run(name, hexes, mk404):
    build, test, setup = RUNS[name]
    hexf = hexes[build]
    d = os.path.join(MK, 'out', name)
    if test.endswith('.gcode'):
        subprocess.run([os.path.join(MK, 'run.sh'), name, hexf, os.path.join(MK, 'tests', test)] + setup,
                       env=dict(os.environ, MK404=mk404), stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
    else:
        # a raw MK404 script; the setup G-code goes in right after the wizard is skipped
        os.makedirs(d, exist_ok=True)
        lines = open(os.path.join(MK, 'tests', test)).read().format(**symbols.get(build, {})).splitlines()
        for f in os.listdir(d):
            if 'eeprom' in f.lower() and test.startswith('tmc_'): os.remove(os.path.join(d, f))
        i = next(k for k, l in enumerate(lines) if l.startswith('Board::WaitMs')) + 1
        for g in reversed(setup):
            lines[i:i] = ['Serial0::SendGCode(%s)' % g, 'Serial0::WaitForLine(ok)']
        open(os.path.join(d, 'script.txt'), 'w').write('\n'.join(lines) + '\n')
        cmd = ['timeout', '600'] + (['xvfb-run', '-a'] if not os.environ.get('DISPLAY') else []) + \
              [mk404, 'Prusa_MK3S', '-g', 'none', '--test', '-m', '-f', hexf, '--script', 'script.txt']
        if any(l.startswith('TelHost::StartTrace') for l in lines):
            cmd += sum([['-t', '%s_<tmc2130.%s_in' % (ax, k)] for ax in 'XYZE' for k in ('step', 'dir')], [])
            cmd += ['-t', 'Power Panic_Power Panic']
        sd = os.path.join(MK, 'tests', SD_FILE.get(test, os.path.splitext(test)[0] + '.sd.gcode'))
        img = os.path.join(d, 'Prusa_MK3S_SDcard.bin')
        if os.path.exists(img): os.remove(img)
        if os.path.exists(sd):
            # FAT32 image with the file as PP.GCO (a 32 MB image does not open files in MK404)
            with open(img, 'wb') as f: f.truncate(64 << 20)
            subprocess.run(['mformat', '-i', img, '-F', '::'], check=True)
            subprocess.run(['mcopy', '-i', img, sd, '::pp.gco'], check=True)
        with open(os.path.join(d, 'run.log'), 'wb') as f:
            subprocess.run(cmd, cwd=d, stdout=f, stderr=subprocess.STDOUT)
        raw = open(os.path.join(d, 'run.log'), 'rb').read().replace(b'\0', b'').decode(errors='replace')
        raw = re.sub(r'\x1b\[[0-9;]*m', '', raw)
        open(os.path.join(d, 'clean.log'), 'w').write(
            '\n'.join(l[:200] for l in raw.splitlines() if 'ALSA' not in l and 'busy:' not in l) + '\n')
    return name

def log(name):
    p = os.path.join(MK, 'out', name, 'clean.log')
    return open(p, errors='replace').read() if os.path.exists(p) else ''

def vcd(name):
    return V.load(os.path.join(MK, 'out', name, 'Prusa_MK3S_VCD.vcd'))

def xy_path_dist(ref, oth):
    from scipy.spatial import cKDTree
    def path(r):
        t = np.sort(np.concatenate([r['X'][0], r['Y'][0]]))
        return np.stack([V.position(r, 'X', t), V.position(r, 'Y', t)], 1)
    d, _ = cKDTree(np.unique(path(ref), axis=0)).query(path(oth))
    return d.max()

def tool(name):
    return os.environ.get('AVR_PREFIX', 'avr-') + name

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--stock', required=True); ap.add_argument('--fts')
    ap.add_argument('--mk404', default='MK404'); ap.add_argument('--jobs', type=int, default=os.cpu_count())
    a = ap.parse_args()
    elfs = {'stock': os.path.abspath(a.stock)}
    if a.fts: elfs['fts'] = os.path.abspath(a.fts)
    runs = [n for n in RUNS if RUNS[n][0] in elfs]
    if 'fts' not in elfs: runs.remove('stock_pa') # only the reference for fts_pa
    hexes = {k: v + '.hex' if os.path.exists(v + '.hex') else os.path.splitext(v)[0] + '.hex' for k, v in elfs.items()}
    mk404 = a.mk404 if os.path.sep not in a.mk404 else os.path.abspath(a.mk404)

    # --- size and static RAM ---
    heap = {}
    for b, e in elfs.items():
        out = subprocess.run([tool('size'), '-A', e], capture_output=True, text=True).stdout
        sec = {l.split()[0]: int(l.split()[1]) for l in out.splitlines() if l.startswith('.') and len(l.split()) >= 2}
        flash = sec.get('.text', 0) + sec.get('.data', 0)
        ram = sec.get('.data', 0) + sec.get('.bss', 0)
        nm = subprocess.run([tool('nm'), e], capture_output=True, text=True).stdout
        m = re.search(r'^([0-9a-f]+) \w __heap_start$', nm, re.M)
        heap[b] = int(m.group(1), 16) & 0xFFFF if m else 0x200 + ram
        symbols[b] = {n: '%04x' % (int(v, 16) & 0xFFFF) for v, n in re.findall(r'^([0-9a-f]+) [BbDd] (\w+)$', nm, re.M)}
        check('size', '%s flash <= %d B' % (b, FLASH_LIMIT), flash <= FLASH_LIMIT,
              'flash %d B (%d B free), static RAM %d B' % (flash, FLASH_LIMIT - flash, ram))

    # --- simulator runs, in parallel ---
    with ThreadPoolExecutor(a.jobs) as ex:
        list(ex.map(lambda n: run(n, hexes, mk404), runs))

    minsp = {}
    for n in runs:
        L = log(n)
        m = re.findall(r'STACK_MIN_SP 0x([0-9a-f]+)', L)
        counts = re.findall(r'Count X: ?([-\d.]+) Y:([-\d.]+)', L)
        ok = bool(m) and 'TIMED OUT' not in L and bool(counts)
        check('run', n, ok, 'finished' if ok else 'did not finish, see out/%s/clean.log' % n)
        if m: minsp[n] = int(m[-1], 16)

    # --- step traces ---
    def same_motion(ref, oth, strict):
        r, o = vcd(ref), vcd(oth)
        bad = []
        for ax in V.AX:
            if r[ax][1].sum() != o[ax][1].sum(): bad.append('%s net %d vs %d' % (ax, r[ax][1].sum(), o[ax][1].sum()))
            if strict and len(r[ax][0]) != len(o[ax][0]): bad.append('%s count %d vs %d' % (ax, len(r[ax][0]), len(o[ax][0])))
        dist = xy_path_dist(r, o)
        dur = (V.span(o)[1] - V.span(o)[0]) - (V.span(r)[1] - V.span(r)[0])
        return bad, dist, dur
    for t in ('print', 'home'):
        if all(n in minsp for n in ('stock_' + t, 'fts0_' + t)):
            bad, dist, dur = same_motion('stock_' + t, 'fts0_' + t, True)
            check('trace', '%s: FTS no shaper = stock' % t, not bad and dist <= 1.0,
                  '; '.join(bad) or 'XY path within %.1f step, duration %+.1f ms' % (dist, dur * 1e3))
        if all(n in minsp for n in ('stock_' + t, 'fts_' + t)):
            bad, dist, dur = same_motion('stock_' + t, 'fts_' + t, False)
            check('trace', '%s: FTS MZV ends where stock ends' % t, not bad,
                  '; '.join(bad) or 'net steps equal, XY path up to %.1f steps off, duration %+.1f ms' % (dist, dur * 1e3))
    for ax, f0 in (('X', 57.0), ('Y', 40.4)):
        s, f = 'stock_ring' + ax.lower(), 'fts_ring' + ax.lower()
        if s in minsp and f in minsp:
            rs, rf = V.ringing(vcd(s), ax, f0), V.ringing(vcd(f), ax, f0)
            check('ringing', '%s at %g Hz: MZV < %d %% of stock' % (ax, f0, RING_RATIO * 100), rf < RING_RATIO * rs,
                  'stock %.1f um, FTS MZV %.2f um' % (rs, rf))

    # --- pressure advance ---
    def e_lead(ref, pa):
        # E of the run with advance minus E of the same run without, aligned on the time X
        # first reaches its largest position (X moves the same in both), and what that should be:
        # K times the E speed of the run without, averaged over the window.
        r, o = vcd(ref), vcd(pa)
        def t_xmax(run):
            p = np.cumsum(run['X'][1]); return run['X'][0][np.argmax(p)]
        dt = t_xmax(o) - t_xmax(r)
        t = np.arange(V.span(r)[0], V.span(r)[1] + 0.2, 1e-3)
        # The two runs can restart a millisecond or two apart after a pause (when the next move
        # starts depends on the 1 ms tick phase), so align each stretch between X/Y pauses of
        # 50 ms or more on its own: the offset that best matches X and Y there.
        xr, yr = V.position(r, 'X', t), V.position(r, 'Y', t)
        still = (np.diff(xr, prepend=xr[0]) == 0) & (np.diff(yr, prepend=yr[0]) == 0)
        cut = np.convolve(still.astype(float), np.ones(50), mode='same') >= 50
        part = np.cumsum(np.diff(cut.astype(int), prepend=1) == -1)
        tw = t + dt
        for k in np.unique(part[~cut]):
            m = (part == k) & ~cut
            c = [(np.abs(V.position(o, 'X', t[m] + dt + d) - xr[m]).sum()
                  + np.abs(V.position(o, 'Y', t[m] + dt + d) - yr[m]).sum(), d)
                 for d in np.arange(-3e-3, 3.05e-3, 1e-4)]
            tw[part == k] = t[part == k] + dt + min(c)[1]
        e0 = V.position(r, 'E', t).astype(float); e1 = V.position(o, 'E', tw).astype(float)
        v = np.clip(np.diff(e0, prepend=e0[0]), 0, None)             # steps per ms, no retracts
        xy = (np.diff(V.position(r, 'X', t), prepend=0) != 0) | (np.diff(V.position(r, 'Y', t), prepend=0) != 0)
        eonly = (v > 0) & ~xy
        v[~xy] = 0                                                   # E-only moves get no advance
        n = int(round(2 * PA_HALF * 1e3))
        want = PA_K * 1e3 * np.convolve(v, np.ones(n) / n, mode='same')
        got = e1 - e0
        # Near an E-only move (retract, unretract) the model above does not hold: the shaper
        # starts X and Y up to its length earlier than E, so which ticks are advanced is not
        # visible in the trace. Compare only 60 ms or more away from them.
        near = np.convolve(eonly.astype(float), np.ones(121), mode='same') > 0
        return got, want, ~near
    if all(n in minsp for n in ('stock_print', 'stock_pa', 'fts_print', 'fts_pa')):
        rs, rp, fp = vcd('stock_print'), vcd('stock_pa'), vcd('fts_pa')
        # (stock LA 1.5 itself can end a step off: it is the reference for the lead only)
        bad = ['%s net %d / %d' % (ax, rs[ax][1].sum(), fp[ax][1].sum()) for ax in V.AX if rs[ax][1].sum() != fp[ax][1].sum()]
        check('pressure', 'K%g: FTS net steps = stock' % PA_K, not bad, '; '.join(bad) or
              'equal (stock with LA: E %+d)' % (rp['E'][1].sum() - rs['E'][1].sum()))
        got, want, far = e_lead('fts_print', 'fts_pa')
        sg = e_lead('stock_print', 'stock_pa')[0]
        err = np.abs(got - want)[far]
        ok = want.max() > 5 and abs(got.max() - want.max()) <= 0.15 * want.max() + 2 and err.max() <= 0.25 * want.max() + 2
        check('pressure', 'K%g: FTS E lead = K x averaged E speed' % PA_K, ok,
              'lead max %.0f steps (expected %.0f, stock LA %.0f), deviation max %.1f, rms %.1f steps'
              % (got.max(), want.max(), sg.max(), err.max(), np.sqrt(np.mean(err ** 2))))

    # --- crash detection ---
    for n in [n for n in ('stock_crash', 'fts_crash') if n in runs]:
        L = log(n)
        counts = re.findall(r'Count X: ?([-\d.]+) Y:([-\d.]+)', L)
        ok = 'CRASH_DETECTEDX' in L and 'CRASH_RECOVER' in L and counts and \
             abs(float(counts[-1][0]) - 50) < 0.01 and abs(float(counts[-1][1]) - 50) < 0.01
        check('crash', '%s: X stall detected, recovered' % n, ok,
              'final X%s Y%s' % counts[-1] if counts else 'no position reported')

    # --- power panic ---
    def motor_stop(r, tp, first):
        # The motors stop when X and Y make no step for 20 ms after the panic (tp). -> the time,
        # and the net steps per axis up to then; first: the sign of each axis' first step (the
        # trace does not show the level of a dir pin before it changes).
        ev = np.sort(np.concatenate([r['X'][0], r['Y'][0]])); ev = ev[ev > tp]
        tstop = tp
        for t in ev:
            if t - tstop > 0.02: break
            tstop = t
        return tstop, {ax: r[ax][1][r[ax][0] <= tstop].sum() * (r[ax][1][0] * first[ax] if len(r[ax][1]) else 1)
                       for ax in first}
    # The script starts the trace right after the print reported X60 Y60 E0. The position the
    # firmware saved shows up in the recovery's 'G1 X.. Y..' and 'G92 E..'; the trace says where
    # the motors stopped after the panic. They must agree to the step (100 steps/mm X/Y, 280 E).
    for n in [n for n in ('stock_pp', 'fts_pp') if n in minsp]:
        L = log(n)
        sv = re.search(r'enqueing "G1 X([-\d.]+) Y([-\d.]+) F', L)
        se = re.search(r'enqueing "G92 E([-\d.]+)"', L)
        ue = re.search(r'UVLO - end (\d+)', L)
        counts = re.findall(r'Count X: ?(-?\d+\.\d+) Y:(-?\d+\.\d+) Z:(-?\d+\.\d+) E:(-?\d+\.\d+)', L)
        try:
            r, panic = V.load_reset(os.path.join(MK, 'out', n, 'Prusa_MK3S_VCD.vcd'))
        except OSError:
            r, panic = None, []
        if not (sv and se and panic and r):
            check('power', '%s: saved position = motor position' % n, False, 'no panic or no recovery, see out/%s/clean.log' % n)
            continue
        tp = panic[0]
        tstop, net = motor_stop(r, tp, {'X': 1, 'Y': 1, 'E': 1})
        motor = (60 + net['X'] / 100.0, 60 + net['Y'] / 100.0, net['E'] / 280.0)
        saved = (float(sv.group(1)), float(sv.group(2)), float(se.group(1)))
        err = [abs(m - s_) for m, s_ in zip(motor, saved)]
        check('power', '%s: saved position = motor position' % n, err[0] < 0.006 and err[1] < 0.006 and err[2] < 0.002,
              'saved X%.3f Y%.3f E%.3f, motors X%.3f Y%.3f E%.3f, stopped %.1f ms after the panic, UVLO handler %s ms'
              % (saved + motor + ((tstop - tp) * 1e3, ue.group(1) if ue else '?')))
        ok = 'Done printing file' in L and counts and \
             [float(v) for v in counts[-1]] == [30.0, 40.0, 0.3, 76.8]
        check('power', '%s: recovered, print finished' % n, ok,
              'final X%s Y%s Z%s E%s' % counts[-1] if counts else 'no position reported')

    # Power panic on a circle of 0.4 mm moves at 45 mm/s (absolute E, G92 E0 every 4 moves), and
    # a crash there with a power panic during the re-homing that follows (it saves the print as
    # the crash left it). The print must resume from the move the motors were in (the file
    # position in 'M26 S..'), as stock does: not from one that the input shaper had taken already
    # but not stepped (that cuts a chord), nor from one that was finished. The saved E must be in
    # that move's E frame.
    for n in [n for n in ('stock_pparc', 'fts_pparc', 'stock_crarc', 'fts_crarc') if n in minsp]:
        L = log(n)
        sd = open(os.path.join(MK, 'tests', 'power_panic_arc.sd.gcode'), 'rb').read()
        moves, off, pos, ef = {}, 0, None, 0.0  # file offset -> (start XY, end XY, start E, end E)
        for l in sd.split(b'\n'):
            m = re.match(rb'G1 X([-\d.]+) Y([-\d.]+)(?: E([-\d.]+))?', l)
            if m:
                end = (float(m.group(1)), float(m.group(2)))
                if m.group(3) and pos: moves[off] = (pos, end, ef, float(m.group(3)))
                pos, ef = end, float(m.group(3) or ef)
            elif l.startswith(b'G92 E0'): ef = 0.0
            off += len(l) + 1
        fp = re.search(r'enqueing "M26 S(\d+)"', L)
        se = re.search(r'enqueing "G92 E([-\d.]+)"', L)
        try:
            r, panic = V.load_reset(os.path.join(MK, 'out', n, 'Prusa_MK3S_VCD.vcd'))
        except OSError:
            r, panic = None, []
        if not (fp and se and panic and r and int(fp.group(1)) in moves and ('pparc' in n or 'CRASH_DETECTED' in L)):
            check('power', '%s: resumes in the move it stopped in' % n, False,
                  'no crash, no panic, no recovery or not on the circle, see out/%s/clean.log' % n)
            continue
        # The power panic stops the motors, or the crash before it: the first pause of X and Y.
        tp = panic[0] if 'pparc' in n else min(r['X'][0][0], r['Y'][0][0])
        _, net = motor_stop(r, tp, {'X': -1, 'Y': 1})
        mx, my = 130 + net['X'] / 100.0, 100 + net['Y'] / 100.0
        # Walk the moves around the one resumed: the distance along the circle to the point
        # nearest to the motors, and to the start and the end of the move resumed.
        offs = sorted(moves); k = offs.index(int(fp.group(1)))
        s0, best = 0.0, (1e9, 0.0)
        for o in offs[max(k - 40, 0):k + 40]:
            a, b = moves[o][:2]
            dx, dy = b[0] - a[0], b[1] - a[1]; ln = np.hypot(dx, dy)
            f = min(max(((mx - a[0]) * dx + (my - a[1]) * dy) / ln ** 2, 0), 1)
            d = np.hypot(a[0] + f * dx - mx, a[1] + f * dy - my)
            if d < best[0]: best = (d, s0 + f * ln)
            if o == offs[k]: start, end = s0, s0 + ln
            s0 += ln
        skipped, replayed = start - best[1], best[1] - end
        e0, e1 = moves[offs[k]][2], moves[offs[k]][3]
        es = float(se.group(1))
        if skipped > 0: where = 'motors %.2f mm before the start of the move resumed' % skipped
        elif replayed > 0: where = 'motors %.2f mm past the end of the move resumed' % replayed
        else: where = 'motors inside the move resumed'
        ok = skipped <= 0.1 and replayed <= 0.1 and e0 - 0.02 <= es <= e1 + 0.02
        check('power', '%s: resumes in the move it stopped in' % n, ok,
              '%s, saved E%.3f (move E%.3f..%.3f)' % (where, es, e0, e1))

    # --- motor currents and chopper config from EEPROM ---
    # tmc_eeprom.txt stores X iRun 22 / iHold 20, Y 24 / 24, Z 40 / 20 and E 0 / 10 (an iRun above 31 or 0, which the
    # menu never writes, keeps its default; the valid iHold next to it is used) and
    # X chopper toff 3, hstr 5, hend 1, tbl 2, sync 5 (bytes d3 b0); tmc_blank.txt stores none.
    # M913 prints hold and run current per axis (the log shows its tabs as dots); D2 dumps tmc2130_chopper_config (4 x 2 bytes).
    want = {'tmcee': ({'X': (20, 22), 'Y': (24, 24), 'Z': (20, 34), 'E': (10, 30)}, 'd3 b0'),
            'tmcff': ({'X': (16, 16), 'Y': (20, 20), 'Z': (34, 34), 'E': (30, 30)}, 'd3 10')}
    for n in [n for n in runs if n.split('_')[1] in want]:
        L = log(n)
        cur, chop = want[n.split('_')[1]]
        got = {ax: (int(h), int(r)) for ax, h, r in re.findall(r'^([XYZE])[\t.](\d+)[\t.](\d+)\.?$', L, re.M)}
        m = re.search(r'^[0-9a-f]+ +([0-9a-f]{2} [0-9a-f]{2})', L[L.find('Read/Write SRAM'):], re.M)
        x = m.group(1) if m else None
        check('eeprom', '%s: %s' % (n, 'stored values, out-of-range Z and E iRun ignored' if 'tmcee' in n else 'blank: defaults'),
              got == cur and x == chop, 'M913 H/R %s, X chopper %s (want %s, %s)' % (' '.join('%s%d/%d' % ((a,) + v) for a, v in sorted(got.items())) or 'none', x,
              ' '.join('%s%d/%d' % ((a,) + v) for a, v in cur.items()), chop))

    # --- stack ---
    for b in elfs:
        sps = {n: sp for n, sp in minsp.items() if RUNS[n][0] == b}
        if not sps: continue
        n, sp = min(sps.items(), key=lambda kv: kv[1])
        free = sp - heap[b]
        check('stack', '%s: >= %d B never touched' % (b, MIN_FREE), free >= MIN_FREE,
              'deepest %d B (in %s), %d B never touched' % (RAMEND - sp, n, free))

    # --- summary ---
    s = ['## Firmware in MK404: stock vs FTS_STEPPER', '', '| | area | check | result |', '|---|---|---|---|']
    s += ['| %s | %s | %s | %s |' % ('✅' if ok else '❌', sec, name, det) for sec, name, ok, det in results]
    s += ['', 'Deepest stack per run: ' + ', '.join('%s %d B' % (n, RAMEND - sp) for n, sp in sorted(minsp.items()))]
    if os.environ.get('GITHUB_STEP_SUMMARY'):
        open(os.environ['GITHUB_STEP_SUMMARY'], 'a').write('\n'.join(s) + '\n')
    nfail = sum(not ok for _, _, ok, _ in results)
    print('\n%d checks, %d failed' % (len(results), nfail))
    return 1 if nfail else 0

if __name__ == '__main__':
    sys.exit(main())
