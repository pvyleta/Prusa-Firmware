"""ztone139.py [--go --bed-clear] [--port COM5] [--build adb3b5404] [--cal 110]
Issue 139: does Z sound better with tone cancelling (M594 Z), at 12 mm/s (M203 Z12, as the stock slicer profile sets) and at 16?
Scored as the ear hears it (ear.py: loudness in sone, sharpness, tones), not by raw level. The headset is not calibrated:
--cal is an assumed dB SPL for full scale; the ratios are printed for 10 dB less and more too.
 A  G28 Z from Z100, M594 Z off / C200 D180, at 12 and at 16 mm/s, 3 each, alternating, with the height where the PINDA
    triggers measured after every home (must not move).
 B  plain Z moves Z20 - Z100 - Z20: off / C200 D180 at 12, then at 16 phase D in 45 degree steps at C100, finer around the best,
    then C; the best one also at 12.
 C  only if B found one clearly less loud than off at 16: G28 Z at 16 mm/s, off / best, 2 each.
Without --go: dry run on a simulated printer and simulated sound, nothing is opened. --go needs --bed-clear: give it only when
the owner has said that the bed is clear (steel sheet on). MOTOR MOVES. No heat, no E, no EEPROM writes; M203 and M594 Z are put back.
Needs: pip install mosqito matplotlib (checked before the port is opened). Headset microphone where it was on 20 December.
A file named STOP in the current folder stops the run (M112). Nobody has to be there: it stops by itself on any
error line, silence, heat target, a trigger height that moves by more than 0.05 mm, or after 25 minutes."""
import sys, os, re, time, json, wave, datetime
import numpy as np
A = sys.argv[1:]; GO = '--go' in A
if '-h' in A or '--help' in A: sys.exit(__doc__)
opt = lambda n, d: A[A.index(n) + 1] if n in A else d
PORT, BUILD = opt('--port', 'COM5'), opt('--build', 'adb3b5404')
CAL = float(opt('--cal', '110'))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ear
if GO and '--bed-clear' not in A: sys.exit('--go needs --bed-clear (the owner has said that the bed is clear). Nothing opened.')
if os.path.exists('STOP'): sys.exit('there is a STOP file, nothing opened')
OUT = ('run_' if GO else 'dry_') + datetime.datetime.now().strftime('%Y%m%d_%H%M%S'); os.mkdir(OUT)
db = lambda p: 10 * np.log10(max(float(p), 1e-20))
rep = open(OUT + '/report.txt', 'w', encoding='utf-8')
def say(*a):
    l = ' '.join(str(x) for x in a); print(l, flush=True); rep.write(l + '\n'); rep.flush()
ALLOWED = re.compile(r'M115|M27|D3 Ax0D66 C2|M105|M503|M400|M119|M84( S\d+)?|G90|G28 W|G28 Z|G4 P\d+|D3 Ax0EFB C4|G1 X100 Y100 F6000|G1 Z[\d.]+ F\d+|'
                     r'M203 Z[\d.]+|M594 Z C-?\d+ D-?\d+ R[01]|M594 E[01]')
BAD = re.compile(r'^error|kill|crash_|resend|emergency|MINTEMP|MAXTEMP|runaway|^start$|unknown command|paused for user|heating failed', re.I)

class Real:
    def __init__(s):
        import serial
        q = serial.Serial(); q.port = PORT; q.baudrate = 115200; q.timeout = .3; q.write_timeout = 5; q.dtr = q.rts = False; q.open(); s.s = q
    def write(s, b): s.s.write(b)
    def readline(s): return s.s.readline()
    def now(s): return time.perf_counter()
    def close(s): s.s.close()

class Fake:
    """printer with a virtual clock and a sound model: every tone is a0(speed) + C k e^iD, as a phasor"""
    def __init__(s): s.n28 = 0; s.t = 0.; s.q = []; s.z = 5.; s.vmax = 16.; s.c = (0, 180); s.hist = []; s.zt = .26
    def now(s): return s.t
    def close(s): pass
    def go(s, z, v):
        v = min(v, s.vmax); d = abs(z - s.z) / v + .06
        s.hist.append((s.t, s.t + d, v, s.c)); s.z = z; return d
    def write(s, b):
        c = b.decode().strip(); r = []; d = .004
        if c == 'M115': r = ['FIRMWARE_NAME:Prusa-Firmware sim_' + BUILD]
        elif c == 'M27': r = ['Not SD printing']
        elif c == 'M105': s.q.append((.004, 'ok T:23.0 /0.0 B:23.0 /0.0')); return
        elif c == 'M503': r = ['echo:  M203 X200.00 Y200.00 Z16.00 E120.00', 'echo:  M203 X100.00 Y100.00 Z16.00 E120.00',
                               'echo:  M594 E1 X A0 B0 C99 D171 R0', 'echo:  M594 E1 Z A0 B0 C0 D180 R0']
        elif c.startswith('D3'): r = ['0x0efb 25 00 00 3b']
        elif c == 'M119': r = ['z_min: ' + ('TRIGGERED' if s.z <= s.zt + 1e-6 else 'open')]
        elif c.startswith('M203'): s.vmax = float(c[6:])
        elif c.startswith('M594 Z'): q = re.findall(r'-?\d+', c[6:]); s.c = (int(q[0]), int(q[1])); r = ['echo:  M594 E1 Z A0 B0 C%d D%d R0' % s.c]
        elif c.startswith('G1 Z'): q = re.findall(r'[\d.]+', c); d = s.go(float(q[1]), float(q[2]) / 60)
        elif c.startswith('G4'): d = int(c[4:]) / 1000
        elif c == 'G28 Z' and os.environ.get('HANG'): s.q += [(2, 'echo:busy: processing')] * 99; return
        elif c == 'G28 Z': s.n28 += 1; s.zt = .26 + (.1 if s.n28 > 2 and os.environ.get('LOOSE') else 0); d = s.go(s.zt, 16); d += s.go(2.26, 16); d += s.go(s.zt, 6.67); s.z = s.zt
        elif c == 'G28 W': d = 12; s.z = .26
        s.q += [(0, x) for x in r] + [(d, 'ok')]
    def readline(s):
        if not s.q: s.t += .3; return b''
        d, l = s.q.pop(0); s.t += d; return (l + '\n').encode()
    def sound(s, t0, t1, fs=48000):
        g = float(os.environ.get('GAIN16', 1)); n = int((t1 - t0) * fs); t = t0 + np.arange(n) / fs; x = np.random.default_rng(1).normal(0, 3e-5, n)
        for a, e, v, (c, d) in s.hist:
            if e < t0 or a > t1: continue
            i = (t >= a) & (t < e)
            k = {12.: (1.5e-3, 180 + 180)}.get(v, (2.5e-4 * g, 40.) if v > 12 else (1e-4, 0.))
            w = k[0] * np.exp(1j * np.radians(k[1])) + (c / 200) * k[0] * .8 * np.exp(1j * np.radians(d))
            x[i] += 1.414 * abs(w) * np.sin(2 * np.pi * 12.5 * v * (t[i] - a)) + (1.5e-4 * np.sin(2 * np.pi * 112 * t[i]) if v > 12 else 0)
        if os.environ.get('KEYS'):
            for j in np.random.default_rng(len(s.hist)).integers(0, n - 500, int(float(os.environ['KEYS']) * (t1 - t0))): x[j:j + 400] += np.random.default_rng(j).normal(0, 3e-3, 400)
        return x

if GO:
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'printer_tests'))
    import sounddevice as sd, sound_test
    MIC = [c for c in sound_test.candidates(sd) if not c[0] and 'WASAPI' in c[4]]
    if not MIC: sys.exit('no headset microphone (plugged in?), port not opened')
    MIC = MIC[0]
dev = Real() if GO else Fake()
log = open(OUT + '/serial.log', 'w', encoding='utf-8'); T0 = dev.now(); hook = None
def note(d, l):
    log.write('%10.4f %s %s\n' % (dev.now() - T0, d, l)); log.flush()
    if hook: hook(d, l)
def limits():
    """before every home and leg: nothing heats, and the run is not taking far longer than planned"""
    if dev.now() - T0 > 25 * 60: raise RuntimeError('over 25 minutes')
    r = ' '.join(cmd('M105')); q = re.search(r'T:([\d.]+) */([\d.]+) B:([\d.]+) */([\d.]+)', r)
    if not q or float(q[2]) or float(q[4]) or float(q[1]) > 50: raise RuntimeError('not cold or a target is set: ' + r)
def cmd(c, tmo=30, most=90):
    assert ALLOWED.fullmatch(c), c
    note('>', c); dev.write((c + '\n').encode()); out = []; last = t0 = dev.now()
    while True:
        if os.path.exists('STOP'): dev.write(b'M112\n'); note('>', 'M112'); raise RuntimeError('STOP file: M112 sent')
        l = dev.readline().decode('utf-8', 'replace').strip()
        if l:
            last = dev.now(); note('<', l); out.append(l)
            if BAD.search(l): raise RuntimeError(l)
            if l.startswith('ok'): return out
        elif dev.now() - last > tmo or dev.now() - t0 > most: raise RuntimeError('silence after ' + c)

def record(name, lines):
    """1.5 s of silence, the commands, 0.5 s; events as (sample, direction, line)"""
    global hook
    ev = []; stat = []
    if GO:
        buf = []; st = [0, 0.]; fs = MIC[3]
        def cb(d, n, t, s):
            buf.append(d[:, 0].copy()); st[0] += n; st[1] = time.perf_counter()
            if s: stat.append(str(s))
        try:
            with sd.InputStream(samplerate=fs, channels=1, device=MIC[2], dtype='float32', callback=cb):
                time.sleep(1.5); hook = lambda d, l: ev.append((st[0] + int((time.perf_counter() - st[1]) * fs), d, l))
                for l in lines: cmd(l)
                time.sleep(.5)
        finally: hook = None
        x = np.concatenate(buf)
    else:
        fs = 48000; a = dev.t; dev.t += 1.5; hook = lambda d, l: ev.append((int((dev.t - a) * fs), d, l))
        for l in lines: cmd(l)
        hook = None; dev.t += .5; x = dev.sound(a, dev.t)
    if stat: say('  note: recording had', len(stat), 'stream flags', stat[0])
    if len(x) < 4 * fs or not np.isfinite(x).all() or not x.any(): raise RuntimeError('no usable sound in ' + name)
    json.dump(dict(fs=fs, ev=ev, stat=stat), open('%s/%s.json' % (OUT, name), 'w'))
    with wave.open('%s/%s.wav' % (OUT, name), 'wb') as w:
        w.setnchannels(1); w.setsampwidth(4); w.setframerate(fs); w.writeframes((np.clip(x, -1, 1) * (2**31 - 1)).astype('<i4').tobytes())
    return fs, ev, x
def hear(fs, y, noise):
    """score at the assumed calibration, and the loudness 10 dB below and above it"""
    r = ear.score(y, noise, fs, CAL, rough=False); F, p, _ = ear.clean(y, noise, fs)
    r['n3'] = np.array([ear.loud(p, F, CAL - 10)[0], r['sone'], ear.loud(p, F, CAL + 10)[0]]); return r
fmt = lambda r: '%.2f sone (room %.2f%s), %.1f dBA, sharpness %.2f, tones %s' % (r['sone'], r['bg_sone'], ', clicks %.0f %%' % (100 * r['clicks']) if r['clicks'] else '', r['dBA'], r['acum'], ' '.join('%dHz(%.0f)' % q[:2] for q in r['tones'][:4]))
ratio = lambda on, off: 'loudness x%.2f (x%.2f / x%.2f if the microphone is 10 dB less / more sensitive than assumed)' % tuple((on / off)[[1, 0, 2]])
oks = lambda ev: [e[0] for e in ev if e[1] == '<' and e[2].startswith('ok')]

def trig(z):
    cmd('G1 Z%.2f F300' % z); cmd('M400'); r = [l for l in cmd('M119') if 'z_min' in l]
    if len(r) != 1: raise RuntimeError('no z_min in M119')
    return 'TRIGGERED' in r[0]
H0 = None
def height():
    """height at which the PINDA triggers, coming down; stops the run when it moves (the probe mount was loose on 25 December)"""
    global H0
    for z in (3, 1.5, .61):
        if trig(z): raise RuntimeError('PINDA already triggered at Z%g' % z)
    for i in range(60, 14, -1):
        if trig(i / 100):
            cmd('G1 Z5 F720'); cmd('M400'); h = i / 100; H0 = H0 or h
            if abs(h - H0) > .051: raise RuntimeError('PINDA now triggers at %.2f, at the start %.2f: probe loose?' % (h, H0))
            return h
    raise RuntimeError('PINDA not triggered down to 0.15')
def tone(s): cmd('M594 Z C%d D%d R0' % s)
OFF = (0, 180)
CLICK = .3
def home(name, v, s, again=True):
    limits(); tone(OFF); cmd('G1 X100 Y100 F6000'); cmd('G1 Z100 F%d' % (v * 60)); cmd('M400'); tone(s)
    fs, ev, x = record(name, ['G28 Z']); a, e = ev[0][0], oks(ev)[-1]; no = x[int(.2 * fs):a - fs // 20]
    n = int((99.7 / v - 1.2) * fs); d1 = e - int(.9 * fs)      # the last 0.9 s: retract and slow second touch
    desc = hear(fs, x[d1 - n:d1], no); touch = hear(fs, x[d1:e], no)
    tone(OFF); cmd('G1 X100 Y100 F6000'); h = height()
    say('  %-12s M594 Z C%d D%d: descent %s; second touch %.2f sone; %.2f s; PINDA at %.2f mm' % (name, *s, fmt(desc), touch['sone'], (e - a) / fs, h))
    if desc['clicks'] > CLICK and again: say('  too many clicks, once more'); return home(name + 'r', v, s, False)
    return desc, touch, h
def compare(tag, v, s, n):
    R = {0: [], 1: []}
    for i in range(2 * n):
        on = (0, 1, 1, 0)[i % 4]; R[on].append(home('%s%d_%s' % (tag, i + 1, ('off', 'on')[on]), v, s if on else OFF))
    m = {k: [np.mean([r[p]['n3'] for r in R[k]], 0) for p in (0, 1)] for k in R}; ac = [np.mean([r[0]['acum'] for r in R[k]]) for k in (0, 1)]
    hs = {k: [r[2] for r in R[k]] for k in R}
    say('RESULT %s, homing at %g mm/s, on against off: descent %s, sharpness %.2f -> %.2f; second touch x%.2f; PINDA height off %s on %s%s' % (
        tag, v, ratio(m[1][0], m[0][0]), *ac, m[1][1][1] / m[0][1][1], hs[0], hs[1],
        '' if abs(np.mean(hs[0]) - np.mean(hs[1])) <= .0101 else '  <-- HOMES AT ANOTHER HEIGHT'))
nleg = 0
def leg(s, v=16, again=True):
    """up and down at v mm/s: loudness, mean of both (at the three calibrations)"""
    global nleg
    nleg += 1; limits(); tone(s); name = 'B%02d_v%d_C%d_D%d' % (nleg, v, *s)
    fs, ev, x = record(name, ['G1 Z100 F%d' % (v * 60), 'G4 P400', 'G1 Z20 F%d' % (v * 60), 'M400']); o = oks(ev); a = ev[0][0]; no = x[int(.2 * fs):a - fs // 20]
    P = [hear(fs, x[int(i + .3 * fs):int(j - .3 * fs)], no) for i, j in ((a, o[1] - .4 * fs), (o[1], o[3]))]
    say('  %-18s up   %s\n  %-18s down %s' % (name, fmt(P[0]), '', fmt(P[1])))
    if max(p['clicks'] for p in P) > CLICK and again: say('  too many clicks, once more'); return leg(s, v, False)
    return (P[0]['n3'] + P[1]['n3']) / 2

ok = False; start = None
try:
    say('issue 139,', 'PRINTER' if GO else 'DRY RUN (simulated printer and sound)', OUT)
    if GO:
        import ctypes; ctypes.windll.kernel32.SetThreadExecutionState(0x80000001)    # the laptop stays awake while this runs
        t = time.time()                                          # opening the port may reset the printer: let it start
        while time.time() - t < 15: dev.readline()
        say('microphone', MIC[4])
    m = cmd('M115')
    if not any(BUILD in l for l in m): raise RuntimeError('another build: ' + m[0][:90])
    if not any('Not SD' in l for l in cmd('M27')): raise RuntimeError('printer not idle')
    limits()
    m = cmd('M503'); vz = [float(q[1]) for l in m if (q := re.search(r'M203 .*Z([\d.]+)', l))]
    q = [q for l in m if (q := re.search(r'M594 E(\d) Z A\S+ B\S+ C(-?\d+) D(-?\d+) R(\d)', l))]
    if not vz or not q: raise RuntimeError('M203 or M594 Z missing in M503')
    say('stored Live Z', cmd('D3 Ax0D66 C2')[:-1]); phase = cmd('D3 Ax0EFB C4'); start = (vz[0], q[0].groups()); say('found: M203 Z%g, M594 E%s Z C%s D%s R%s; kept for the end' % (vz[0], *q[0].groups()))
    for l in ('M84 S3600', 'G90', 'G28 W', 'G1 Z5 F720', 'G1 X100 Y100 F6000', 'M400'): cmd(l)
    say('PINDA height at the start', height())
    for v in (12, 16): say('\nA: G28 Z at %d mm/s' % v); cmd('M203 Z%d' % v); compare('A%d_' % v, v, (200, 180), 3)
    say('\nB: plain Z moves'); cmd('M203 Z16'); cmd('G1 Z20 F960'); cmd('M400')
    D0 = (200, 180); q = [leg(s, 12) for s in (OFF, D0, D0, OFF)]; off12 = (q[0] + q[3]) / 2
    say('RESULT B at 12 mm/s, C200 D180 against off:', ratio((q[1] + q[2]) / 2, off12))
    off = [leg(OFF)]; res = {}
    def run(s):
        if s not in res: res[s] = leg(s)
    best = lambda: min(res, key=lambda s: res[s][1])
    for d in range(0, 360, 45): run((100, d))
    off.append(leg(OFF)); b = best()
    for e in (-22, 22): run((100, (b[1] + e) % 360))
    b = best()
    for c in (50, 150, 200, 240): run((c, b[1]))
    run(D0)
    off.append(leg(OFF)); b = best(); o = np.mean(off, 0); q = [p[1] for p in off]; spread = (max(q) - min(q)) / o[1]
    say('RESULT B at 16 mm/s (off repeats within %.0f %%): C200 D180 against off: %s' % (100 * spread, ratio(res[D0], o)))
    say('RESULT B at 16 mm/s: best C%d D%d against off: %s' % (*b, ratio(res[b], o)))
    say('RESULT B at 12 mm/s with that setting against off:', ratio(leg(b, 12), off12))
    if res[b][1] < o[1] * (1 - max(.15, 2 * spread)): say('\nC: G28 Z at 16 mm/s with it'); compare('C', 16, b, 2)
    else: say('no setting clearly less loud than off at 16 mm/s: C left out')
    now = cmd('D3 Ax0EFB C4')
    if now != phase: say('NOTE: the stored X / Y home phases changed during this run (0x0EFB..0x0EFE): before', phase[:-1], 'now', now[:-1])
    ok = True
except BaseException as e: say('STOPPED', repr(e))
finally:
    hook = None
    try:
        if start and not os.path.exists('STOP'):
            v, (e, c, d, r) = start
            for l in ('M203 Z%g' % v, 'M594 Z C%s D%s R%s' % (c, d, r), 'M594 E' + e) + (('G1 Z25 F720', 'M400', 'M84') if ok else ()): cmd(l)
            say('settings put back' + (', Z at 25, motors off' if ok else '; motors left on, nothing moved after the stop'))
    except BaseException as e: say('could not put the settings back (a reset does):', repr(e))
    say('ALL DONE' if ok else 'NOT FINISHED', '%.1f min' % ((dev.now() - T0) / 60)); dev.close()
sys.exit(not ok)
