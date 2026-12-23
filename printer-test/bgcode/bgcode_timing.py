#!/usr/bin/env python3
"""Times the on-printer .bgcode -> .gcode conversion (M1100) on the real SD card.

Needs the test firmware (bgcode_timing_MULTILANG.hex) and benchy.bgcode copied to the card's root folder.
Usage: python bgcode_timing.py COM5 [runs] [file.bgcode to upload first, e.g. benchy.bgcode | - ] [8.3 name if -]
Upload: test-only M1101 (base64 lines with a CRC-8 each, about 8 min for 2 MB), then the card's CRC-32 of the
whole file is compared with the original.
Prints the converter's own timing lines and saves everything to bgcode_timing.log.
The printer stays idle (no heating, no motion); M503 is compared before and after.
"""
import base64, os, re, sys, time, zlib
import serial

port = sys.argv[1] if len(sys.argv) > 1 else "COM5"
runs = int(sys.argv[2]) if len(sys.argv) > 2 else 2
upload = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] != "-" else None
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


def cmd(g, until=None, timeout=30):
    """sends g, reads until `until` matches and then until its "ok" """
    log.write(">> " + g + "\n")
    s.write((g + "\n").encode())
    out = lines(until, timeout) if until else []
    if not out or not out[-1].startswith("ok"):
        out += lines(lambda l: l.startswith("ok"), timeout)
    return out


lines(lambda l: "SD card ok" in l or "SD init fail" in l, 60)
time.sleep(2)
before = [l for l in cmd("M503") if l.startswith(("M", "echo:  M"))]
listing = cmd("M20", lambda l: "End file list" in l)


def crc8(c, data):
    for b in data:
        c ^= b
        for _ in range(8):
            c = ((c << 1) ^ 0x07) & 0xFF if c & 0x80 else (c << 1) & 0xFF
    return c


def send_file(path):
    data = open(path, "rb").read()
    name = "BENCHY.BGC"
    r = cmd("M1101 O%d %s" % (len(data), name))
    if not any("M1101 open" in l for l in r):
        raise SystemExit("upload: " + " / ".join(r))
    pos, t0, last = 0, time.time(), 0
    while pos < len(data):
        chunk = data[pos:pos + 59]
        payload = chunk + bytes([crc8(crc8(0, [pos & 0xFF]), chunk)])
        g = "M1101 D" + base64.b64encode(payload).decode().rstrip("=")
        s.write((g + "\n").encode())
        bad = None
        while True:
            l = s.readline().decode("ascii", "replace").strip()
            if not l:
                bad = pos  # no answer: send it again from here
                break
            if l.startswith("M1101 resend"):
                bad = int(l.split()[2])
            elif l.startswith("ok"):
                break
        if bad is not None:
            log.write("resend from %d\n" % bad)
            cmd("M1101 R%d" % bad)
            pos = bad
            continue
        pos += len(chunk)
        if time.time() - last > 30:
            last = time.time()
            print("upload %d of %d B, %.0f s" % (pos, len(data), last - t0))
    r = [l for l in cmd("M1101 C", lambda l: l.startswith("M1101 done"), 300) if l.startswith("M1101 done")]
    crc = "%08x" % zlib.crc32(data)
    ok = r[-1].endswith("crc " + crc) and ("size %d written %d" % (len(data), len(data))) in r[-1]
    print("upload %.0f s: %s, PC crc %s -> %s" % (time.time() - t0, r[-1], crc, "MATCH" if ok else "MISMATCH"))
    if not ok:
        raise SystemExit("upload failed")


# M20 does not list .bgcode files: the name is the uploaded one, or the 8.3 name given as 4th argument
bench = ["BENCHY.BGC"]
if upload:
    send_file(upload)
elif len(sys.argv) > 4:
    bench = [sys.argv[4]]
for i in range(runs):
    t = time.time()
    out = cmd("M1100 " + bench[0], lambda l: l.startswith("bgcode: result"), 900)
    for l in out:
        if l.startswith("bgcode:"):
            print(l)
    print("run %d: %.1f s wall clock" % (i + 1, time.time() - t))
after = [l for l in cmd("M503") if l.startswith(("M", "echo:  M"))]
print("M503 same before and after:", before == after)
print(cmd("M105")[-1])
