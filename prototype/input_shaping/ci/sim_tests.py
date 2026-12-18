#!/usr/bin/env python3
"""Runs the whole firmware in the MK404 simulator, stock build against the FTS_STEPPER build,
and checks what can be checked without a printer:

  - every run finishes (no script time-out, final position reported);
  - FTS with no shaper (M593 T0) makes the same steps as stock: same count and net steps per
    axis, XY path within one step of the stock path;
  - FTS with MZV at the printer's 57 / 40.4 Hz ends at the same place (same net steps);
  - the ringing a fast single-axis move leaves on a 2nd order resonance is well below stock;
  - crash detection: a stalled X motor is detected, the printer recovers and keeps going;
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
    'stock_crash': ('stock', 'crash.txt', []),
    'fts_crash':   ('fts', 'crash.txt', [MZV]),
}

results = []   # (section, check, ok, detail)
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
        lines = open(os.path.join(MK, 'tests', test)).read().splitlines()
        i = next(k for k, l in enumerate(lines) if l.startswith('Board::WaitMs')) + 1
        for g in reversed(setup):
            lines[i:i] = ['Serial0::SendGCode(%s)' % g, 'Serial0::WaitForLine(ok)']
        open(os.path.join(d, 'script.txt'), 'w').write('\n'.join(lines) + '\n')
        cmd = ['timeout', '600'] + (['xvfb-run', '-a'] if not os.environ.get('DISPLAY') else []) + \
              [mk404, 'Prusa_MK3S', '-g', 'none', '--test', '-m', '-f', hexf, '--script', 'script.txt']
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

    # --- crash detection ---
    for n in [n for n in ('stock_crash', 'fts_crash') if n in runs]:
        L = log(n)
        counts = re.findall(r'Count X: ?([-\d.]+) Y:([-\d.]+)', L)
        ok = 'CRASH_DETECTEDX' in L and 'CRASH_RECOVER' in L and counts and \
             abs(float(counts[-1][0]) - 50) < 0.01 and abs(float(counts[-1][1]) - 50) < 0.01
        check('crash', '%s: X stall detected, recovered' % n, ok,
              'final X%s Y%s' % counts[-1] if counts else 'no position reported')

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
