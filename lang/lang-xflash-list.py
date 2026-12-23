#!/usr/bin/env python3
"""List the messages whose translations stay in the external flash (lang-build.py --xflash).

A message qualifies when the firmware reads it only through _TX() (full-screen message functions,
which can read text from the external flash). A message that is used in any other way as well stays in
the copied part, because _T() must return a pointer into the internal flash.

Also checks that _O(), which returns the built-in English text, is only used with messages that have one
(PROGMEM_IB in Firmware/messages.cpp; not PROGMEM_IM, which is built in only with the MMU).
"""
import argparse
import os
import re
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('src', help='Firmware source directory')
    ap.add_argument('out', help='output list')
    ap.add_argument('--none', action='store_true', help='only check: empty list (EXP_XT, no text is copied)')
    args = ap.parse_args()

    tx = set()
    other = set()
    original = set()
    builtin = set()
    for root, _, files in os.walk(args.src):
        for name in files:
            if not name.endswith(('.c', '.cpp', '.h')):
                continue
            text = open(os.path.join(root, name), encoding='utf-8', errors='replace').read()
            for arg in re.findall(r'\b_TX\s*(\([^()]*\))', text): # one message or a choice (a ? b : c)
                tx.update(re.findall(r'\bMSG_\w+', arg))
            if name not in ('messages.cpp', 'messages.h'):
                # any other use: _T(), tables, ...
                rest = re.sub(r'\b_TX\s*\([^()]*\)', '', re.sub(r'//.*', '', text))
                other.update(re.findall(r'\bMSG_\w+', rest))
            original.update(re.findall(r'\b_O\s*\(\s*(MSG_\w+)\s*\)', text))
            builtin.update(re.findall(r'\b(MSG_\w+)\s*\[\s*\]\s*PROGMEM_IB\b', text))
    if original - builtin:
        sys.exit('_O() needs a PROGMEM_IB message: ' + ' '.join(sorted(original - builtin)))
    names = [] if args.none else sorted(tx - other)

    data = ''.join(n + '\n' for n in names)
    # only touch the file when it changes, so that the catalogs are not rebuilt every time
    if not os.path.exists(args.out) or open(args.out).read() != data:
        with open(args.out, 'w') as fd:
            fd.write(data)
    return 0


if __name__ == '__main__':
    exit(main())
