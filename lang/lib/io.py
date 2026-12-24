import os
import sys
import ast

# English texts of printers with external flash that are only in the catalogs: addresses and alignment,
# same values as in Firmware/language.h (see there) and cmake/lang_ext.ld
LANG_EXT_BASE = 0x8000
LANG_EXT_ALIGN = 16
# pointers from here on are text in the selected catalog, same value as in Firmware/language.h
LANG_XVP_BASE = 0xC000

# serial texts and tables that the firmware reads from the external flash (section .xdata, XSTR() and XD_ATTR
# in Firmware/language.h): address of the section and the magic number of its header behind the catalogs
XD_BASE = 0x6000
XD_MAGIC = 0x54414458

def info(msg):
    print(os.path.basename(sys.argv[0]) + ": " + msg)

def warn(msg):
    print(os.path.basename(sys.argv[0]) + ": " + msg, file=sys.stderr)

def fatal(msg):
    warn(msg)
    exit(1)


def load_map(path):
    fd = open(path, "r")

    # check the header
    if fd.readline() != 'OFFSET\tSIZE\tNAME\tID\tSTRING\n':
        fatal("invalid map file")

    # parse symbols
    syms = []
    for line in fd:
        line = line.rstrip('\n')
        offset, size, name, tr_id, data = line.split('\t', 4)
        data = ast.literal_eval(data)
        tr_id = int(tr_id) if len(tr_id) else None
        syms.append({'offset': int(offset, 16),
                     'size': int(size, 16),
                     'id': tr_id,
                     'name': name,
                     'data': data})
    return syms
