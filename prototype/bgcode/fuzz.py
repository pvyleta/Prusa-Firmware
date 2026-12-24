#!/usr/bin/env python3
"""Random .bgcode files for the converter (Firmware/bgcode.cpp, bgcode_asm.cpp) and what libbgcode makes of them.

usage: fuzz.py <dir> <count> [seed]      writes <dir>/f<i>.bgcode, <dir>/f<i>.ref and <dir>/f<i>.bad (damaged)

The files hold what the converter has special paths for: every kind of MeatPacked byte, comments (packing off),
0xFF commands and lone 0xFF bytes, full characters at the end of a block, heatshrink references of every length
and distance (also over the end of a 512 B slot and of the 4 KB window, and cut by the end of a block), blocks of
0 B and of multiples of 512 B. The reference is a plain port of libbgcode's MeatPack::unbinarize()."""
import os, random, struct, sys, zlib

TBL = b"0123456789. \nGX"
PARAM = b"XYZEFIJRSGPWHCA"


def unbinarize(mp):
    """MeatPacked bytes of one G-code block -> text (libbgcode MeatPack::unbinarize with the comments extension)"""
    out = bytearray()
    st = dict(packing=False, nospace=False, active=False, count=0, fq=0, cbuf=0, add_space=False)

    def text(c):
        if c == 0x47 and (not out or out[-1] == 10):  # G at the start of a line
            st['add_space'] = True
            out.append(c)
            return
        if c == 10:
            st['add_space'] = False
            if not out or out[-1] != 10:
                out.append(c)
            return
        if c == 32:
            st['add_space'] = False
        elif st['add_space'] and c in PARAM:
            out.append(32)
        out.append(c)

    def char(n):
        return 0x45 if n == 11 and st['nospace'] else TBL[n]

    def rx(c):
        if not st['packing']:
            text(c)
        elif st['fq']:
            text(c)
            if st['cbuf']:
                text(st['cbuf'])
                st['cbuf'] = 0
            st['fq'] -= 1
        elif c & 15 == 15:
            st['fq'] += 1
            if c >> 4 == 15:
                st['fq'] += 1
            else:
                st['cbuf'] = char(c >> 4)
        else:
            c0 = char(c & 15)
            text(c0)
            if c0 != 10:
                if c >> 4 == 15:
                    st['fq'] += 1
                else:
                    text(char(c >> 4))

    for c in mp:
        if c == 0xFF:
            if st['count']:
                st['active'], st['count'] = True, 0
            else:
                st['count'] = 1
        elif st['active']:
            if c == 251: st['packing'] = True
            elif c in (250, 249): st['packing'] = False
            elif c == 247: st['nospace'] = True
            elif c == 246: st['nospace'] = False
            st['active'] = False
        else:
            if st['count']:
                st['count'] = 0
                rx(0xFF)
            rx(c)
    return bytes(out)


def mp_stream(rnd, n):
    """n MeatPacked bytes with every kind of byte the converter tells apart"""
    out = bytearray()
    if rnd.random() < 0.8:
        out += b"\xff\xff\xf7" if rnd.random() < 0.8 else b""  # no spaces: the 12th character is E
        out += b"\xff\xff\xfb"
    while len(out) < n:
        r = rnd.random()
        if r < 0.45:    # two digits
            out.append(rnd.randrange(11) | rnd.randrange(11) << 4)
        elif r < 0.75:  # any two nibbles
            out.append(rnd.randrange(256))
        elif r < 0.85:  # full characters
            out.append(rnd.choice([0x0F | rnd.randrange(11) << 4, rnd.randrange(11) | 0xF0, 0xEF, 0xBF]))
            out.append(rnd.choice(b"YZFM-;XEG \n*") if rnd.random() < 0.9 else rnd.randrange(256))
        elif r < 0.90:  # a comment: packing off, text, packing on
            out += b"\xff\xff\xfa"
            out += bytes(rnd.choice(b";TYPE:Perimeter width=0.45 G1 X\n\n \x80\xfe") for _ in range(rnd.randrange(40)))
            if rnd.random() < 0.9:
                out += b"\xff\xff\xfb"
        elif r < 0.94:  # other commands, known or not
            out += b"\xff\xff" + bytes([rnd.choice([246, 247, 249, 250, 251, 0, 255, rnd.randrange(256)])])
        elif r < 0.97:  # a lone 0xFF, or three
            out += b"\xff" * rnd.choice([1, 1, 3])
        else:
            out += b"\xcc" * rnd.randrange(1, 4)  # newlines
    return bytes(out[:n])


def heatshrink(rnd, data, cut):
    """data as a heatshrink 12/4 stream, with references where the data repeats; cut: the last reference
    runs past the end of the data"""
    bits = []

    def put(v, n):
        bits.extend((v >> (n - 1 - i)) & 1 for i in range(n))

    i = 0
    while i < len(data):
        best = None
        if i and rnd.random() < 0.6:
            # candidates: the distances the decoder treats specially, and random ones
            for off in [1, 2, 16, 255, 256, 257, 511, 512, 513, 3840, 4080, 4095, 4096] + [rnd.randrange(1, 4097) for _ in range(8)]:
                if off > i:
                    continue
                n = 0
                while n < 16 and i + n < len(data) and data[i + n] == data[i + n - off]:
                    n += 1
                if n and (best is None or n > best[1] or (n == best[1] and rnd.random() < 0.3)):
                    best = (off, n)
        if best and (best[1] > 1 or rnd.random() < 0.3):
            off, n = best
            if cut and i + n == len(data):
                n = min(16, n + rnd.randrange(1, 8))  # more than the block holds
            put(0, 1); put(off - 1, 12); put(n - 1, 4)
            i += n
        else:
            put(1, 1); put(data[i], 8)
            i += 1
    bits += [0] * (-len(bits) % 8)
    out = bytes(sum(b << (7 - k) for k, b in enumerate(bits[j:j + 8])) for j in range(0, len(bits), 8))
    return out + b"\0" * rnd.choice([0, 0, 0, 1])  # libbgcode's stream may end in padding


def repetitive(rnd, n):
    """MeatPacked bytes that repeat, as G-code does, so that references are frequent and long"""
    out = bytearray(mp_stream(rnd, min(n, 64)))
    while len(out) < n:
        if rnd.random() < 0.7:
            off = rnd.choice([1, 3, 17, 256, 512, 4095, 4096, rnd.randrange(1, 4097)])
            if off <= len(out):
                for _ in range(rnd.randrange(1, 40)):
                    out.append(out[-off])
                continue
        out += mp_stream(rnd, rnd.randrange(1, 12))[-rnd.randrange(1, 12):]
    return bytes(out[:n])


def block(rnd, btype, comp, payload, usize, params):
    head = struct.pack("<HHI", btype, comp, usize) + (struct.pack("<I", len(payload)) if comp else b"")
    body = head + params + payload
    return body + struct.pack("<I", zlib.crc32(body))


def make(rnd):
    f = bytearray(b"GCDE" + struct.pack("<IH", 1, 1))
    ref = bytearray()
    f += block(rnd, 0, 0, b"Producer=fuzz\n", 14, struct.pack("<H", 0))          # file metadata, skipped
    for _ in range(rnd.randrange(1, 6)):
        n = rnd.choice([0, 1, 511, 512, 513, 1024, 4096, 4097, 8192, rnd.randrange(20000), rnd.randrange(3000)])
        mp = repetitive(rnd, n)
        f += block(rnd, 1, 3, heatshrink(rnd, mp, rnd.random() < 0.5), len(mp), struct.pack("<H", 2))
        ref += unbinarize(mp)
        if rnd.random() < 0.3:  # a thumbnail between the G-code blocks, skipped
            png = bytes(rnd.randrange(256) for _ in range(rnd.randrange(700)))
            f += block(rnd, 5, 0, png, len(png), b"\0" * 6)
    return bytes(f), bytes(ref)


def damage(rnd, f):
    """a few bytes of the file changed, anywhere behind the file header"""
    f = bytearray(f)
    for _ in range(rnd.randrange(1, 4)):
        f[rnd.randrange(10, len(f))] = rnd.randrange(256)
    return bytes(f)


if __name__ == "__main__":
    d, count = sys.argv[1], int(sys.argv[2])
    rnd = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    os.makedirs(d, exist_ok=True)
    for i in range(count):
        f, ref = make(rnd)
        open(os.path.join(d, "f%d.bgcode" % i), "wb").write(f)
        open(os.path.join(d, "f%d.ref" % i), "wb").write(ref)
        open(os.path.join(d, "f%d.bad" % i), "wb").write(damage(rnd, f))
