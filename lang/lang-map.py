#!/usr/bin/env python3
from collections import defaultdict
import argparse
import elftools.elf.elffile
import struct
import sys
import zlib

from lib.io import warn, fatal, LANG_EXT_BASE, LANG_EXT_ALIGN, LANG_XVP_BASE, XD_BASE, XD_MAGIC


def warn_sym(name, start, size, msg):
    warn(f'{name}[{start:x}+{size:x}]: {msg}')


def get_lang_symbols(elf, symtab):
    # fetch language markers
    pri_start = symtab.get_symbol_by_name("__loc_pri_start")[0].entry.st_value
    pri_end = symtab.get_symbol_by_name("__loc_pri_end")[0].entry.st_value
    text_data = elf.get_section_by_name('.text').data()

    # texts that are not in the firmware image (printers with external flash, PROGMEM_I1 in
    # Firmware/language.h): in a section of their own, which only gives them addresses
    ext_index = elf.get_section_index('.loc_ext')
    ext_data = b''
    if ext_index is not None:
        ext_sec = elf.get_section(ext_index)
        ext_data = ext_sec.data()
        if ext_data and ext_sec['sh_addr'] != LANG_EXT_BASE:
            fatal(f'section .loc_ext at 0x{ext_sec["sh_addr"]:x} instead of 0x{LANG_EXT_BASE:x}')
        if LANG_EXT_BASE + len(ext_data) > LANG_XVP_BASE:
            fatal(f'section .loc_ext: {len(ext_data)} bytes, texts reach LANG_XVP_BASE 0x{LANG_XVP_BASE:x}')

    # extract translatable symbols
    syms = []
    sym_id = 0
    for sym in sorted(symtab.iter_symbols(), key=lambda x: x.entry.st_value):
        sym_start = sym.entry.st_value
        sym_size = sym.entry.st_size
        sym_end = sym_start + sym_size
        ext = ext_index is not None and sym.entry.st_shndx == ext_index
        if sym_size > 0 and (ext or (sym_start >= pri_start and sym_end <= pri_end)):
            if ext:
                data = ext_data[sym_start - LANG_EXT_BASE:sym_end - LANG_EXT_BASE]
                if sym_start % LANG_EXT_ALIGN:
                    fatal(f'{sym.name}: not aligned to {LANG_EXT_ALIGN} bytes')
            else:
                data = text_data[sym_start:sym_end]

            # perform basic checks on the language section
            if data[0] != 255 or data[1] != 255:
                warn_sym(sym.name, sym_start, sym_size, 'invalid location offset')
            if data[-1] != 0:
                warn_sym(sym.name, sym_start, sym_size, 'unterminated string')

            syms.append({'start': sym_start,
                         'size': sym_size,
                         'name': sym.name,
                         'id': sym_id,
                         'data': data[2:-1]})
            sym_id += 1

    return syms


def get_xdata(elf):
    # serial texts and tables for the external flash (XSTR(), XD_ATTR in Firmware/language.h)
    sec = elf.get_section_by_name('.xdata')
    if sec is None or sec['sh_size'] == 0:
        return b''
    if sec['sh_addr'] != XD_BASE:
        fatal(f'section .xdata at 0x{sec["sh_addr"]:x} instead of 0x{XD_BASE:x}')
    if XD_BASE + sec['sh_size'] > LANG_EXT_BASE:
        fatal(f'section .xdata: {sec["sh_size"]} bytes, reaches LANG_EXT_BASE 0x{LANG_EXT_BASE:x}')
    return sec.data()


def write_xdata(path, data, signature):
    # behind the catalogs, with a header like theirs (lang_table_header_t; xd_find() in Firmware/language.c)
    out = b''
    if data:
        size = 16 + len(data) + (len(data) & 1)
        body = struct.pack("<IHHHHI", XD_MAGIC, size, 0, 0, 0x7864, signature) + data + b'\0' * (len(data) & 1)
        cksum = sum(c << (0 if i % 2 else 8) for i, c in enumerate(body)) & 0xffff
        out = body[:8] + struct.pack("<H", cksum) + body[10:]
    with open(path, 'wb') as fd:
        fd.write(out)


def fw_signature(syms, elf=None):
    # Printers with internal flash only: any id which is stable when the translatable string do not change
    # would do, so build it out of the firmware translation symbol table itself.
    # With external flash (elf given) the texts must belong to exactly this firmware: also use the whole
    # firmware, which includes its version and git commit (FW_COMMIT_HASH).
    data = b''
    if elf is not None:
        data = elf.get_section_by_name('.text').data() + elf.get_section_by_name('.data').data()
        data += get_xdata(elf)
    for sym in syms:
        data += struct.pack("<HHH", sym['start'], sym['size'], sym['id'])
        data += sym['name'].encode('ascii') + b'\0'
        data += sym['data'] + b'\0'
    return zlib.crc32(data)


def get_sig_sym(symtab, syms, elf=None):
    pri_sym = symtab.get_symbol_by_name('_PRI_LANG_SIGNATURE')[0]
    pri_sym_data = fw_signature(syms, elf)
    pri_sym = {'start': pri_sym.entry.st_value,
               'size': pri_sym.entry.st_size,
               'name': pri_sym.name,
               'id': '',
               'data': pri_sym_data}
    return pri_sym


def patch_binary(path, syms, pri_sym):
    fw = open(path, "r+b")

    # signature
    fw.seek(pri_sym['start'])
    fw.write(struct.pack("<I", pri_sym['data']))

    # string IDs
    for sym in syms:
        if sym['start'] < LANG_EXT_BASE:
            fw.seek(sym['start'])
            fw.write(struct.pack("<H", sym['id']))


def check_duplicate_data(syms):
    data_syms = defaultdict(list)
    for sym in syms:
        data_syms[sym['data']].append(sym)
    for data, sym_list in data_syms.items():
        if len(sym_list) > 1:
            sym_names = [x['name'] for x in sym_list]
            warn(f'symbols {sym_names} contain the same data: {data}')


def output_map(syms):
    print('OFFSET\tSIZE\tNAME\tID\tSTRING')
    for sym in syms:
        print('{:04x}\t{:04x}\t{}\t{}\t{}'.format(sym['start'], sym['size'], sym['name'], sym['id'], sym['data']))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('elf', help='Firmware ELF file')
    ap.add_argument('bin', nargs='?', help='Firmware BIN file')
    ap.add_argument('--xdata', help='output: the .xdata section for the external flash, to follow the catalogs')
    args = ap.parse_args()

    # extract translatable symbols
    elf = elftools.elf.elffile.ELFFile(open(args.elf, "rb"))
    symtab = elf.get_section_by_name('.symtab')
    syms = get_lang_symbols(elf, symtab)

    # pointers at or above LANG_EXT_BASE or LANG_XVP_BASE (Firmware/language.h) mean text in the external
    # flash: all data in the internal flash must lie below (it precedes the code, which starts at __ctors_start)
    xflash = any(sym['start'] >= LANG_EXT_BASE for sym in syms)
    ctors = symtab.get_symbol_by_name('__ctors_start')
    if xflash and ctors[0].entry.st_value >= LANG_EXT_BASE:
        fatal(f'__ctors_start 0x{ctors[0].entry.st_value:x}: data reaches LANG_EXT_BASE 0x{LANG_EXT_BASE:x}')
    xdata = get_xdata(elf)
    if xdata and ctors[0].entry.st_value >= XD_BASE:
        fatal(f'__ctors_start 0x{ctors[0].entry.st_value:x}: data reaches XD_BASE 0x{XD_BASE:x}')
    pri_sym = get_sig_sym(symtab, syms, elf if xflash else None)
    if args.xdata:
        write_xdata(args.xdata, xdata, pri_sym['data'])

    # do one additional pass to check for symbols containing the same data
    check_duplicate_data(syms)

    # output the symbol table map
    output_map(syms + [pri_sym])

    # patch the symbols in the final binary
    if args.bin is not None:
        patch_binary(args.bin, syms, pri_sym)

    return 0

if __name__ == '__main__':
    exit(main())
