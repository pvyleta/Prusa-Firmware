#!/usr/bin/env python3
"""LCD screenshots from MK404, as used for docs/img/menus (docs/menus.md).

usage: HEX=fw.hex MK404=path/to/MK404 lcd_shots.py outdir step...
steps: p press the knob, cw[N] / ccw[N] turn it, s:name save the LCD as outdir/name.png, w<ms> wait,
       g:<G-code> send G-code and wait for ok, t:<text> wait for text on the LCD, x:<line> raw MK404 script line
env:   SD an SD card image to use (default: a blank 128 MB one), PRE script lines before boot, separated by ;
Example, the Input shaping menu: lcd_shots.py out "g:M960 T2 X52.4 Y41.8" p cw4 p cw8 p s:input-shaping-1
Needs xvfb-run, and mtools only for your own SD images."""
import sys, os, subprocess, shutil
from PIL import Image
HEX = os.path.abspath(os.environ['HEX'])
MK = os.path.abspath(os.environ.get('MK404', 'MK404')) if os.sep in os.environ.get('MK404', '') else os.environ.get('MK404', 'MK404')
out = sys.argv[1]; steps = sys.argv[2:]
d = os.path.join(out, '_run'); shutil.rmtree(d, ignore_errors=True); os.makedirs(d)
sd = os.environ.get('SD')
if sd: shutil.copy(sd, os.path.join(d, 'Prusa_MK3S_SDcard.bin'))
else:  # 128 MB: smaller MK404 images are FAT32 with too few clusters for the firmware
    subprocess.run(['xvfb-run', '-a', MK, '--sdimage', 'Prusa_MK3S_SDcard.bin', '--image-size', '128M'], cwd=d,
                   stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT, check=True)
L = ['ScriptHost::SetTimeoutMs(120000)', 'ScriptHost::SetQuitOnTimeout(1)',
     'EEPROM::Poke(3935,0)', 'EEPROM::Poke(3238,31)', 'EEPROM::Poke(4087,1)']
L += [l for l in os.environ.get('PRE', '').split(';') if l]
L += ['Serial0::WaitForLineContains(SD card ok)', 'Board::WaitMs(3000)']
snaps = []
for s in steps:
    if s == 'p': L += ['Encoder::PressAndRelease()', 'Board::WaitMs(700)']
    elif s.startswith('cw'): L += ['Encoder::TwistCW()', 'Board::WaitMs(150)'] * int(s[2:] or 1); L += ['Board::WaitMs(400)']
    elif s.startswith('ccw'): L += ['Encoder::TwistCCW()', 'Board::WaitMs(150)'] * int(s[3:] or 1); L += ['Board::WaitMs(400)']
    elif s.startswith('s:'): L += ['GLHelper::Snapshot(%s)' % s[2:], 'Board::WaitMs(300)']; snaps.append(s[2:])
    elif s.startswith('w'): L += ['Board::WaitMs(%s)' % s[1:]]
    elif s.startswith('g:'): L += ['Serial0::SendGCode(%s)' % s[2:], 'Serial0::WaitForLine(ok)']
    elif s.startswith('t:'): L += ['LCD::WaitForText(%s,-1)' % s[2:]]
    elif s.startswith('x:'): L += [s[2:]]
    else: sys.exit('bad step ' + s)
L += ['Board::Quit()']
open(os.path.join(d, 'script.txt'), 'w').write('\n'.join(L) + '\n')
r = subprocess.run(['timeout', '900', 'xvfb-run', '-a', '-s', '-screen 0 1280x1024x24', MK, 'Prusa_MK3S', '--test', '-m',
                    '-f', HEX, '--script', 'script.txt'], cwd=d, stdout=open(os.path.join(d, 'log.txt'), 'w'), stderr=subprocess.STDOUT)
for n in snaps:
    f = os.path.join(d, n + '.png')
    if not os.path.exists(f): print('missing', n); continue
    # the 2D window is 500 px wide; the LCD is its top 164 px. 16 colours keep the files small
    Image.open(f).crop((0, 0, 500, 164)).convert('RGB').quantize(16).save(os.path.join(out, n + '.png'))
print('rc', r.returncode, len(snaps), 'snaps')
