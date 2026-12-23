#!/usr/bin/env python3
"""Turns a G-code file into an MK404 script: boot, skip the wizard, run the lines one by one
(waiting for each 'ok', which is the only flow control there is) and trace the step pins.

usage: make_script.py [--sd NAME] test.gcode out.txt [setup ...]

Lines up to a line ';TRACE' run before the trace starts (homing, positioning); the setup
G-codes given on the command line (for example 'M960 T2 X57 Y40.4') run first of all. A setup
entry with '::' in it is an MK404 script line and goes in before the firmware boots (for
example 'EEPROM::Poke(3086,90)').

With --sd the firmware prints the file NAME from the SD card image instead (M23, M24), all of it
traced; run.sh puts the test file on the card under that name."""
import re, sys

args = sys.argv[1:]
sd = None
if args[0] == '--sd':
    sd, args = args[1], args[2:]
src, out, setup = args[0], args[1], args[2:]
pokes = [g for g in setup if '::' in g]
setup = [g for g in setup if '::' not in g]
lines = [l.split(';')[0].strip() if not l.startswith(';TRACE') else ';TRACE' for l in open(src)]
lines = [l for l in lines if l]
if ';TRACE' not in lines or sd: lines = [';TRACE'] + [l for l in lines if l != ';TRACE']
i = lines.index(';TRACE')
pre, body = setup + lines[:i], lines[i + 1:]

def send(g):
    return ['Serial0::SendGCode(%s)' % g, 'Serial0::WaitForLine(ok)']
def sync():
    return ['Serial0::SendGCode(M400)', 'Serial0::SendGCode(M114)', 'Serial0::WaitForLineContains(Count)']

s = ['ScriptHost::SetTimeoutMs(120000)',
     # wizard off, calibration marked as done
     'EEPROM::Poke(3935,0)', 'EEPROM::Poke(3238,31)', 'EEPROM::Poke(4087,1)'] + pokes + \
    ['Serial0::WaitForLineContains(%s)' % ('SD card ok' if sd else 'SD init fail'), 'Board::WaitMs(2000)']
for g in pre: s += send(g)
s += sync() + ['TelHost::StartTrace()']
if sd:
    # A script time-out is at most 134 s (2^31 AVR cycles), heating up takes longer: give it a
    # minute, then wait for homing, for every 20 % of progress the file reports (M73) and the end.
    pct = sorted({int(p) for p in re.findall(r'^M73 P(\d+)', open(src).read(), re.M) if int(p) % 20 == 0 and int(p) > 0})
    # A preheated printer (Heater_*::SetTemp before boot) homes within seconds: no minute to wait.
    warm = any(p.startswith('Heater_') for p in pokes)
    s += send('M23 ' + sd) + send('M24') + ([] if warm else ['Board::WaitMs(60000)']) + \
         ['Serial0::WaitForLineContains(tmc2130_home_exit)'] + \
         ['Serial0::WaitForLineContains(NORMAL MODE: Percent done: %d;)' % p for p in pct] + \
         ['Serial0::WaitForLineContains(Done printing file)']
else:
    for g in body: s += send(g)
s += sync() + ['TelHost::StopTrace()', 'Board::Quit()']
open(out, 'w').write('\n'.join(s) + '\n')
