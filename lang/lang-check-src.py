#!/usr/bin/env python3
"""Checks that the firmware uses its translated texts in a way that works for every language.

* _O(MSG_...) returns the built-in English text: only for messages that have one (PROGMEM_IB in
  Firmware/messages.cpp; not PROGMEM_IM, which is built in only with the MMU).
* _TR(MSG_...) copies at most one display line (TXT_LEN in Firmware/language.h): only for messages with a
  size comment of one row and at most 20 columns (lang-check.py holds the translations to it).
"""
import argparse
import os
import re
import sys

TXT_LEN = 20


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('src', help='Firmware source directory')
    ap.add_argument('stamp', nargs='?', help='file to create when all is well')
    args = ap.parse_args()

    original = set()
    in_ram = set()
    builtin = set()
    size = {}
    for root, _, files in os.walk(args.src):
        for name in files:
            if not name.endswith(('.c', '.cpp', '.h')):
                continue
            with open(os.path.join(root, name), encoding='utf-8', errors='replace') as fd:
                text = fd.read()
            original.update(re.findall(r'\b_O\s*\(\s*(MSG_\w+)\s*\)', text))
            for arg in re.findall(r'\b_TR\s*\(((?:[^()]|\([^()]*\))*)\)', text):  # one message or a choice (a ? b : c)
                in_ram.update(re.findall(r'\bMSG_\w+', arg))
            builtin.update(re.findall(r'\b(MSG_\w+)\s*\[\s*\]\s*PROGMEM_IB\b', text))
            for msg, cols, rows in re.findall(r'\b(MSG_\w+)\s*\[\s*\]\s*PROGMEM_I\w+\s*=.*////.*?\bc=(\d+)(?:\s+r=(\d+))?', text):
                size[msg] = (int(cols), int(rows or 1))

    errors = []
    if original - builtin:
        errors.append('_O() needs a PROGMEM_IB message: ' + ' '.join(sorted(original - builtin)))
    long = [m for m in sorted(in_ram) if size.get(m, (TXT_LEN + 1, 1))[0] > TXT_LEN or size[m][1] > 1]
    if long:
        errors.append(f'_TR() needs a message of one row with c={TXT_LEN} at most: ' + ' '.join(long))
    if errors:
        sys.exit('\n'.join(errors))
    if args.stamp:
        with open(args.stamp, 'w'):
            pass
    return 0


if __name__ == '__main__':
    sys.exit(main())
