#!/usr/bin/env python3
"""Make the damaged multi-language hex files of the simulator tests (dailylang runs).

Arguments: kind, directory of the build (build_gen/MK3S), output hex.
  stale  firmware as released, but the catalogs in the external flash belong to another firmware
  badcs  one wrong byte in the part of the Czech catalog that is copied to the internal flash
  none   no language at all: nothing in the external flash, no English in _SEC_LANG
"""
import os
import struct
import sys


def ihex(data):
    out = []
    for off in range(0, len(data), 16):
        if off % 0x10000 == 0:
            seg = off >> 16
            rec = bytes([2, 0, 0, 4, seg >> 8, seg & 0xff])
            out.append(':' + rec.hex().upper() + '%02X' % (-sum(rec) & 0xff))
        chunk = data[off:off + 16]
        rec = bytes([len(chunk), (off >> 8) & 0xff, off & 0xff, 0]) + chunk
        out.append(':' + rec.hex().upper() + '%02X' % (-sum(rec) & 0xff))
    out.append(':00000001FF')
    return '\n'.join(out) + '\n'


def main():
    kind, build, out = sys.argv[1:4]
    fw = open(os.path.join(build, 'MK3S_lang_patch%s.bin' % ('' if kind == 'none' else '_en')), 'rb').read()
    cat = bytearray(open(os.path.join(build, 'lang', 'MK3S_cat.bin'), 'rb').read())
    # header (lang_table_header_t): magic, size, count, checksum, code, signature
    pos = 0
    while pos < len(cat):
        size = struct.unpack_from('<H', cat, pos + 4)[0]
        if kind == 'stale':
            cat[pos + 12] ^= 1
        elif kind == 'badcs' and cat[pos + 10:pos + 12] == b'sc':
            cat[pos + 2000] ^= 1
        pos += size
    with open(out, 'w') as f:
        f.write(ihex(fw))
        if kind != 'none':
            f.write(ihex(bytes(cat)))


if __name__ == '__main__':
    main()
