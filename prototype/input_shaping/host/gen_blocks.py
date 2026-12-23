#!/usr/bin/env python3
"""Mini planner: turns a list of moves into trapezoid blocks the way Firmware/planner.cpp does
(classic jerk junctions, reverse/forward pass, integer trapezoid maths), and writes them as a C
table for the host and AVR harnesses. Only used to feed the stepper prototype with realistic
input."""
import math, os, sys

# steps/mm X Y Z E. MK3S default: 100 for XY (1.8 deg at 16 usteps or 0.9 deg at 8 usteps).
# SPM_XY=200 in the environment models 0.9 deg motors at 16 usteps.
_xy = float(os.environ.get('SPM_XY', '100'))
SPM = [_xy, _xy, 400.0, 280.0]
MAX_JERK = [10.0, 10.0, 0.4, 4.5]
MINIMAL_STEP_RATE = 120

class Block: pass

def plan(moves, accel):
    """moves: list of (x, y, z, e, feed_mm_s) absolute targets, starting from 0."""
    pos = [0, 0, 0, 0]
    blocks = []
    for (x, y, z, e, feed) in moves:
        tgt = [round(v * s) for v, s in zip((x, y, z, e), SPM)]
        d = [t - p for t, p in zip(tgt, pos)]
        pos = tgt
        cnt = max(abs(v) for v in d)
        if cnt < 1: continue
        b = Block()
        b.steps = [abs(v) for v in d]
        b.dirbits = sum((1 << i) for i, v in enumerate(d) if v < 0)
        b.count = cnt
        dmm = [v / s for v, s in zip(d, SPM)]
        mm = math.sqrt(dmm[0]**2 + dmm[1]**2 + dmm[2]**2)
        if mm < 1e-6: mm = abs(dmm[3])
        b.mm = mm
        b.nominal_speed = feed
        b.nominal_rate = math.ceil(cnt * feed / mm)
        b.unit = [v / mm for v in dmm]
        b.acc_st = math.ceil(accel * cnt / mm)
        b.accel = accel
        b.speed_factor = b.nominal_rate / b.nominal_speed
        # pressure advance as planner.cpp's use_advance_lead: extruding with XY(Z) motion, no
        # Z hop, no combined retract (e/D at most 3)
        dxyz = math.sqrt(dmm[0]**2 + dmm[1]**2 + dmm[2]**2)
        b.pa = int(dxyz > 1e-6 and dmm[3] >= 0 and abs(dmm[2]) < 0.5 and dmm[3] / dxyz <= 3.0)
        blocks.append(b)
    # junction speeds (classic jerk)
    n = len(blocks)
    safe = lambda b: min(b.nominal_speed, min(MAX_JERK[i] / 2 / abs(b.unit[i]) for i in range(4) if abs(b.unit[i]) > 1e-9))
    for i, b in enumerate(blocks):
        if i == 0:
            b.max_entry = safe(b)
        else:
            p = blocks[i - 1]
            vj = min(p.nominal_speed, b.nominal_speed)
            f = 1.0
            for a in range(4):
                dv = abs(b.unit[a] * vj - p.unit[a] * vj)
                if dv > MAX_JERK[a]: f = min(f, MAX_JERK[a] / dv)
            b.max_entry = max(vj * f, min(safe(b), safe(p)))
        b.entry = b.max_entry
    # reverse pass
    nxt_entry = 0.05
    for b in reversed(blocks):
        vmax = math.sqrt(nxt_entry**2 + 2 * b.accel * b.mm)
        b.entry = min(b.entry, vmax)
        nxt_entry = b.entry
    # forward pass
    for i in range(n - 1):
        b, nb = blocks[i], blocks[i + 1]
        vmax = math.sqrt(b.entry**2 + 2 * b.accel * b.mm)
        nb.entry = min(nb.entry, vmax)
    for i, b in enumerate(blocks):
        exit_speed = blocks[i + 1].entry if i + 1 < n else 0.05
        trapezoid(b, b.entry, exit_speed)
    return blocks

def trapezoid(b, entry, exit_):
    ir = max(MINIMAL_STEP_RATE, math.ceil(entry * b.speed_factor)); ir = min(ir, b.nominal_rate)
    fr = max(MINIMAL_STEP_RATE, math.ceil(exit_ * b.speed_factor)); fr = min(fr, b.nominal_rate)
    a = max(1, b.acc_st)
    a2, a4 = 2 * a, 4 * a
    acc = (b.nominal_rate**2 - ir**2 + a2 - 1) // a2
    dec = (b.nominal_rate**2 - fr**2) // a2
    plateau = 0
    if acc + dec < b.count:
        plateau = b.count - acc - dec
    else:
        if fr * fr >= ir * ir:
            acc = fr * fr - ir * ir + a4 - 1
            if b.count & 1: acc += a2
            acc //= a4
            acc += b.count >> 1
            acc = min(acc, b.count)
        else:
            dec = ir * ir - fr * fr
            if b.count & 1: dec += a2
            dec //= a4
            dec += b.count >> 1
            dec = min(dec, b.count)
            acc = b.count - dec
    b.accelerate_until = acc
    b.decelerate_after = acc + plateau
    b.initial_rate, b.final_rate = ir, fr
    b.acceleration_rate = int(a * (float(1 << 24) / 2e6))

def paths(name):
    m = []
    if name == 'ring':       # one fast X move and a stop: the classic ringing excitation
        m += [(60, 0, 0, 0, 150)]
        return m, 2500
    if name == 'ringxy':     # the same for both axes, one after the other, with extrusion
        m += [(60, 0, 0, 2, 150), (60, 50, 0, 4, 150)]
        return m, 2500
    if name == 'square':     # perimeters with hard corners
        e = 0
        for k in range(2):
            for (x, y) in ((40, 0), (40, 40), (0, 40), (0, 0)):
                e += 1.3; m.append((x, y, 0, e, 100))
        return m, 2500
    if name == 'circle':     # many tiny segments, all four direction quadrants
        e = 0; r = 15; n = 180
        m.append((r, 0, 0, 0, 150))
        for k in range(1, 2 * n + 1):
            ang = 2 * math.pi * k / n
            e += 2 * math.pi * r / n * 0.033
            m.append((r * math.cos(ang), r * math.sin(ang), 0.2 * k / n, e, 80))
        m.append((0, 0, 0.4, e - 0.8, 150))
        return m, 2500
    if name == 'fast':       # high speed travel style moves, 300 mm/s = 30 kHz
        m += [(200, 0, 0, 0, 300), (0, 200, 0, 0, 300), (200, 200, 0, 0, 300), (0, 0, 0, 0, 300)]
        return m, 4000
    if name == 'diag':       # worst case for FTS_FINE: X and Y both just under 16 kHz, with extrusion
        m += [(150, 150, 0, 6, 219), (0, 0, 0, 12, 219), (150, 150, 0, 18, 219), (0, 0, 0, 24, 219)]
        return m, 4000
    if name == 'diagmax':    # worst case named for event stepping: X and Y both at the MK3S limit
                             # (200 mm/s = 20 kHz each, 40k steps/s) with fast extrusion (~4 kHz E)
        m += [(150, 150, 0, 12, 283), (0, 0, 0, 24, 283), (150, 150, 0, 36, 283), (0, 0, 0, 48, 283)]
        return m, 4000
    if name == 'diag200':    # a 200 mm/s print move on the diagonal (141 mm/s = 14.1 kHz per axis)
                             # with the extrusion of a 0.45 x 0.2 mm line (8 mm/s filament, 2.2 kHz E)
        d = 212.13 * 0.04
        m += [(150, 150, 0, d, 200), (0, 0, 0, 2 * d, 200), (150, 150, 0, 3 * d, 200), (0, 0, 0, 4 * d, 200)]
        return m, 4000
    if name == 'diagtravel': # travel on the diagonal with both axes at the 200 mm/s limit (283 mm/s), no E
        m += [(150, 150, 0, 0, 283), (0, 0, 0, 0, 283), (150, 150, 0, 0, 283), (0, 0, 0, 0, 283)]
        return m, 4000
    if name == 'eunload':    # E alone at the filament unload speed (7000 mm/min = 32.7 kHz), and back
        m += [(0, 0, 0, -60, 116.7), (0, 0, 0, 0, 116.7)]
        return m, 2000
    if name == 'circlefast': # a fast circle: every per-axis step rate up to 20 kHz, all quadrants
        e = 0; r = 30; n = 120
        m.append((r, 0, 0, 0, 200))
        for k in range(1, 2 * n + 1):
            ang = 2 * math.pi * k / n
            e += 2 * math.pi * r / n * 0.033
            m.append((r * math.cos(ang), r * math.sin(ang), 0, e, 200))
        return m, 4000
    if name == 'zlift':      # Z alone at its 12 mm/s limit (4.8 kHz), up and down (issue 69)
        m += [(0, 0, 20, 0, 12), (0, 0, 0, 0, 12)]
        return m, 200
    if name == 'ztravel':    # a travel at 200 mm/s per axis together with a Z lift at 12 mm/s
        m += [(150, 150, 1.5, 0, 283), (0, 0, 3, 0, 283), (150, 150, 1.5, 0, 283), (0, 0, 0, 0, 283)]
        return m, 4000
    if name == 'pawiden':    # extruded lines with short stops between (M572 W made wider, see proto_tests.sh)
        e = 0; x = 0
        for gap in (0.3, 0.5, 0.7, 0.9, 1.2):
            x += 8; e += 0.4; m.append((x, 0, 0, e, 60))
            m.append((x, gap, 0, e, 60))   # a short travel at right angles: E stands for ~20-50 ms
            x += 8; e += 0.4; m.append((x, gap, 0, e, 60))
            m.append((x, 0, 0, e, 60))
        return m, 2500
    if name == 'mix':
        out = []
        for nme in ('ringxy', 'square', 'circle'):
            mm, _ = paths(nme)
            base = out[-1] if out else (0, 0, 0, 0, 0)
            out += [(base[0] * 0 + x, base[1] * 0 + y, z, base[3] + e, f) for (x, y, z, e, f) in [(0, 0, 0, 0, 150)] + mm]
        return out, 2500
    raise SystemExit('unknown path ' + name)

if __name__ == '__main__':
    name = sys.argv[1]; out = sys.argv[2]
    moves, accel = paths(name)
    if len(sys.argv) > 3: accel = float(sys.argv[3])
    blocks = plan(moves, accel)
    with open(out, 'w') as f:
        f.write('// generated by gen_blocks.py %s accel=%g\n' % (name, accel))
        f.write('#define TEST_NBLOCKS %d\n' % len(blocks))
        f.write('static const fts_block_t test_blocks[TEST_NBLOCKS] TEST_PROGMEM = {\n')
        for b in blocks:
            f.write(' {{%d,%d,%d,%d},%d,%d,%d,%d,%d,%d,%d,%d,%d},\n' % (*b.steps, b.count, b.dirbits,
                    b.accelerate_until, b.decelerate_after, b.nominal_rate, b.initial_rate, b.final_rate, b.acceleration_rate, b.pa))
        f.write('};\n')
        tot = [0] * 4
        for b in blocks:
            for a in range(4): tot[a] += -b.steps[a] if b.dirbits & (1 << a) else b.steps[a]
        f.write('static const int32_t test_final_pos[4] = {%d,%d,%d,%d};\n' % tuple(tot))
    print('%s: %d blocks' % (name, len(blocks)))
