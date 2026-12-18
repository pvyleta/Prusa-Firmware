#!/usr/bin/env python3
"""Turns a G-code file into an MK404 script: boot, skip the wizard, run the lines one by one
(waiting for each 'ok', which is the only flow control there is) and trace the step pins.

usage: make_script.py test.gcode out.txt [setup G-code ...]

Lines up to a line ';TRACE' run before the trace starts (homing, positioning); the setup
G-codes given on the command line (for example 'M593 T2 X57 Y40.4') run first of all."""
import sys

src, out, setup = sys.argv[1], sys.argv[2], sys.argv[3:]
lines = [l.split(';')[0].strip() if not l.startswith(';TRACE') else ';TRACE' for l in open(src)]
lines = [l for l in lines if l]
if ';TRACE' not in lines: lines = [';TRACE'] + lines
i = lines.index(';TRACE')
pre, body = setup + lines[:i], lines[i + 1:]

def send(g):
    return ['Serial0::SendGCode(%s)' % g, 'Serial0::WaitForLine(ok)']
def sync():
    return ['Serial0::SendGCode(M400)', 'Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)']

s = ['ScriptHost::SetTimeoutMs(120000)',
     # wizard off, calibration marked as done
     'EEPROM::Poke(3935,0)', 'EEPROM::Poke(3238,31)', 'EEPROM::Poke(4087,1)',
     'Serial0::WaitForLineContains(SD init fail)', 'Board::WaitMs(2000)']
for g in pre: s += send(g)
s += sync() + ['TelHost::StartTrace()']
for g in body: s += send(g)
s += sync() + ['TelHost::StopTrace()', 'Board::Quit()']
open(out, 'w').write('\n'.join(s) + '\n')
