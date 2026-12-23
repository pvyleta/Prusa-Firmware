#!/usr/bin/env python3
"""List the messages whose translations stay in the external flash (lang-build.py --xflash).

A message qualifies when the firmware reads it only through _TX() (full-screen message functions,
which can read text from the external flash). A message that is also read through _T() stays in the
copied part, because _T() must return a pointer into the internal flash.
"""
import argparse
import os
import re


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('src', help='Firmware source directory')
    ap.add_argument('out', help='output list')
    args = ap.parse_args()

    tx = set()
    other = set()
    for root, _, files in os.walk(args.src):
        for name in files:
            if not name.endswith(('.c', '.cpp', '.h')):
                continue
            text = open(os.path.join(root, name), encoding='utf-8', errors='replace').read()
            tx.update(re.findall(r'\b_TX\s*\(\s*(MSG_\w+)\s*\)', text))
            other.update(re.findall(r'\b_T\s*\(\s*(MSG_\w+)\s*\)', text))
    names = sorted(tx - other)

    data = ''.join(n + '\n' for n in names)
    # only touch the file when it changes, so that the catalogs are not rebuilt every time
    if not os.path.exists(args.out) or open(args.out).read() != data:
        with open(args.out, 'w') as fd:
            fd.write(data)
    return 0


if __name__ == '__main__':
    exit(main())
