"""Read or write the MK3S external flash through the firmware's own loader (Firmware/optiboot_xflash.cpp).
usage: xflash_tool.py PORT read  OUT.bin [BYTES]   (default: all 262144)
       xflash_tool.py PORT write LANG.hex          (second section of a MULTILANG hex; reads it back)
Opening the port resets the printer; the loader answers in the first 2 s after the firmware starts."""
import sys, time, serial

def load(f):
    mem, base = {}, 0
    for l in open(f):
        b = bytes.fromhex(l.strip()[1:])
        if not b: continue
        assert sum(b) & 255 == 0, 'hex checksum'
        n, a, t, d = b[0], b[1] << 8 | b[2], b[3], b[4:-1]
        if t == 0:
            for i in range(n): mem[base + a + i] = d[i]
        elif t == 2: base = (d[0] << 8 | d[1]) << 4
        elif t == 4: base = (d[0] << 8 | d[1]) << 16
        elif t == 1: break
    return bytes(mem.get(i, 255) for i in range(max(mem) + 1))

class X:
    def __init__(s, port):
        # The timeout must never change while the port is open: pyserial then sets the line coding again
        # (SetCommState on Windows), the printer's USB chip restarts its UART, and bytes get lost or made up.
        s.p = serial.Serial(port, 115200, timeout=.05)
        try: s.p.dtr = False; s.p.rts = False; time.sleep(.1); s.p.reset_input_buffer(); s.p.dtr = True; s.p.rts = True
        except OSError: pass  # a pty (simulator)
        buf = b''; end = time.time() + 15
        while b'start\n' not in buf:
            if time.time() > end: sys.exit('no "start" from the firmware: %r' % buf[-80:])
            buf += s.p.read(64)
        s.p.write(b'w25x20cl_enter\n'); buf = b''
        while b'w25x20cl_cfm\n' not in buf:
            c = s.get(1)
            if not c: sys.exit('no answer from the loader: %r' % buf[-80:])
            buf += c
        s.ext = None; s.cmd(b'P')
        sig = s.cmd(b'u', 3); print('signature', sig.hex())
        if sig != b'\x1e\x98\x01' and sig != b'\x09\x08\x07': sys.exit('unexpected signature')
    def get(s, n, t=3):
        r, end = b'', time.time() + t
        while len(r) < n and time.time() < end: r += s.p.read(n - len(r))
        return r
    def cmd(s, c, n=0):
        s.p.write(c + b' '); r = s.get(n + 2)
        if len(r) != n + 2 or r[0] != 0x14 or r[-1] != 0x10: sys.exit('loader answered %r to %r' % (r[:8], c[:8]))
        return r[1:-1]
    def addr(s, a):
        if a >> 17 != s.ext:
            s.ext = a >> 17; s.cmd(bytes([0x56, 0x4d, 0, s.ext, 0]), 1)
        w = (a >> 1) & 0xffff
        s.cmd(bytes([0x55, w & 15, w & 0xf0, w >> 8 & 15, w >> 8 & 0xf0]))
    @staticmethod
    def ln(n): return bytes([n >> 8 & 15, n >> 8 & 0xf0, n & 15, n & 0xf0])
    def read(s, n):
        o = b''
        for a in range(0, n, 256):
            s.addr(a); o += s.cmd(b't' + s.ln(256) + b'F', 256)
            if a % 16384 == 0: print('read', a, flush=True)
        return o[:n]
    def write(s, d):
        for a in range(0, len(d), 256):
            page = d[a:a + 256].ljust(256, b'\xff')
            # the printer's USB chip takes ';' (3b) as the start of its own command: program such a page
            # twice, with 3f and fb instead, which leaves 3b in the flash (as PrusaSlicer does)
            for p in [page.replace(b';', b'\x3f'), page.replace(b';', b'\xfb')] if b';' in page else [page]:
                s.addr(a); s.cmd(b'd' + s.ln(256) + b'F' + p)
            if a % 16384 == 0: print('write', a, flush=True)
    def close(s): s.cmd(b'Q'); s.p.close()

port, what, f = sys.argv[1:4]
if what == 'write': data = load(f); print(len(data), 'bytes to write')
x = X(port)
if what == 'read':
    open(f, 'wb').write(x.read(int(sys.argv[4]) if len(sys.argv) > 4 else 262144)); print('saved', f)
else:
    x.write(data); r = x.read(len(data)); bad = [i for i in range(len(data)) if r[i] != data[i]]
    print('VERIFY OK' if not bad else 'VERIFY FAILED: %d bytes differ, first at %d' % (len(bad), bad[0]))
x.close()
