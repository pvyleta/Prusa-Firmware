#!/usr/bin/env python3
"""Make a MULTILANG hex with one language already copied to the internal flash (simulator tests).

The real printer copies the selected catalog from the external flash at boot with the bootloader's help
(update_sec_lang_from_external_flash); MK404 does not run that path, so this writes what it would write:
the part of the catalog before its external flash messages (lang-build.py --xflash) at _SEC_LANG.
EEPROM_LANG (4094) = 1 then selects it.
Arguments: avr-nm, MK3S_lang_base, MK3S_lang_patch.bin, catalog (or '' for none), the catalogs as hex
for the external flash (or /dev/null), output hex.
"""
import struct
import subprocess
import sys


def ihex(data, base=0):
    out = []
    for off in range(0, len(data), 16):
        addr = base + off
        if addr >> 16 != (addr - 16) >> 16 or off == 0:
            seg = addr >> 16
            rec = bytes([2, 0, 0, 4, seg >> 8, seg & 0xff])
            out.append(':' + rec.hex().upper() + '%02X' % (-sum(rec) & 0xff))
        chunk = data[off:off + 16]
        rec = bytes([len(chunk), (addr >> 8) & 0xff, addr & 0xff, 0]) + chunk
        out.append(':' + rec.hex().upper() + '%02X' % (-sum(rec) & 0xff))
    out.append(':00000001FF')
    return '\n'.join(out) + '\n'


def main():
    nm, elf, patch_bin, cat, cat_hex, out = sys.argv[1:7]
    syms = subprocess.run([nm, elf], capture_output=True, text=True, check=True).stdout
    sec = next(int(l.split()[0], 16) for l in syms.splitlines() if l.endswith(' _SEC_LANG'))
    fw = bytearray(open(patch_bin, 'rb').read())
    if cat:
        c = open(cat, 'rb').read()
        count = struct.unpack_from('<H', c, 6)[0]
        copy = struct.unpack_from('<H', c, 16 + 2 * count)[0]
        fw[sec:sec + copy] = c[:copy]
        print('%s: %d of %d bytes of %s at 0x%x' % (out, copy, len(c), cat, sec))
    with open(out, 'w') as f:
        f.write(ihex(bytes(fw)))
        f.write(open(cat_hex).read())


if __name__ == '__main__':
    main()
