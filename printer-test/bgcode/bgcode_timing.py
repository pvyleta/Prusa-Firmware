#!/usr/bin/env python3
"""Times the on-printer .bgcode -> .gcode conversion (M1100) on the real SD card.

Needs the test firmware (bgcode_timing_MULTILANG.hex) and benchy.bgcode copied to the card's root folder.
Usage: python bgcode_timing.py COM5 [runs]
Prints the converter's own timing lines and saves everything to bgcode_timing.log.
The printer stays idle (no heating, no motion); M503 is compared before and after.
"""
import re, sys, time
import serial

port = sys.argv[1] if len(sys.argv) > 1 else "COM5"
runs = int(sys.argv[2]) if len(sys.argv) > 2 else 2
log = open("bgcode_timing.log", "a", encoding="utf-8")
s = serial.Serial(port, 115200, timeout=1)  # opening the port resets the printer


def lines(until, timeout):
    out, t = [], time.time()
    while time.time() - t < timeout:
        l = s.readline().decode("ascii", "replace").strip()
        if not l:
            continue
        log.write(l + "\n")
        out.append(l)
        if until(l):
            return out
    raise SystemExit("timed out waiting; see bgcode_timing.log")


def cmd(g, until=lambda l: l.startswith("ok"), timeout=30):
    log.write(">> " + g + "\n")
    s.write((g + "\n").encode())
    return lines(until, timeout)


lines(lambda l: "SD card ok" in l or "SD init fail" in l, 60)
time.sleep(2)
before = [l for l in cmd("M503") if l.startswith(("M", "echo:  M"))]
listing = cmd("M20", lambda l: "End file list" in l)
names = [l.split()[0] for l in listing if l.upper().split()[0].endswith(".BGC")] if listing else []
bench = [n for n in names if n.upper().startswith("BENCHY")]
if not bench:
    raise SystemExit("benchy.bgcode not on the card's root folder: " + ", ".join(names))
for i in range(runs):
    t = time.time()
    out = cmd("M1100 " + bench[0], lambda l: l.startswith("bgcode: result"), 900)
    out += lines(lambda l: l.startswith("ok"), 30)
    for l in out:
        if l.startswith("bgcode:"):
            print(l)
    print("run %d: %.1f s wall clock" % (i + 1, time.time() - t))
after = [l for l in cmd("M503") if l.startswith(("M", "echo:  M"))]
print("M503 same before and after:", before == after)
print(cmd("M105")[-1])
