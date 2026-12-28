#!/usr/bin/env python3
"""Several printers on one Raspberry Pi Zero 2 W with PrusaLink (docs/prusalink.md).

Runs on the Pi, on Prusa's multi-instance image. Needs nothing but its Python.

  sudo python3 pi.py setup    make room in the 512 MB of RAM and keep other programs off the printers' ports.
                              Safe to run again. --camera leaves the camera and its memory alone.
  sudo python3 pi.py status   which printers are plugged in, which PrusaLink runs for which, memory and load
"""
import argparse
import configparser
import glob
import os
import re
import subprocess
import sys
import time

CONFIG_TXT = "/boot/firmware/config.txt"
INSTANCES = "/etc/prusalink/multi_instance.ini"
ZRAM_UNIT = "/etc/systemd/system/zram-swap.service"
STOP_LIMIT = "/etc/systemd/system/rc-local.service.d/stop-limit.conf"
PRUSA_VENDOR = "2c99"
# PrusaLink's multi-instance mode only takes USB serial numbers of this form (VALID_SN_REGEX)
VALID_SN = re.compile(r"^CZPX\d{4}X\d{3}X.\d{5}$")

# Compressed swap in RAM, used before the swap file on the SD card
ZRAM_SERVICE = """[Unit]
Description=Compressed swap in RAM

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/bin/sh -c 'modprobe zram && d=$$(zramctl --find --size 256M --algorithm lz4) && mkswap $$d && swapon -p 100 $$d'

[Install]
WantedBy=multi-user.target
"""

# The image starts PrusaLink from rc.local. Its manager can hang when it is stopped, and systemd sets rc.local no
# limit, so a restart of the Pi would wait forever
STOP_LIMIT_CONF = """[Service]
TimeoutStopSec=30
"""


def read(path, default=""):
    try:
        with open(path, encoding="utf-8", errors="replace") as file:
            return file.read()
    except OSError:
        return default


def write(path, text):
    """Replaces the file in one step: a power cut leaves the old one or the new one"""
    with open(path + ".new", "w", encoding="utf-8") as file:
        file.write(text)
        file.flush()
        os.fsync(file.fileno())
    os.replace(path + ".new", path)


def parse_ini(path):
    ini = configparser.ConfigParser(interpolation=None)
    ini.read_string(read(path))
    return ini


def instances():
    """(number, serial number, config file) of the printers the PrusaLink manager knows"""
    ini = parse_ini(INSTANCES)
    found = [(int(ini[s]["number"]), ini[s]["serial_number"], ini[s]["config_path"])
             for s in ini.sections() if "serial_number" in ini[s]]
    return sorted(found)


# ---- setup ----

def set_gpu_mem(text):
    """config.txt with gpu_mem=16 for all models, the least the firmware takes (64 by default)"""
    if re.search(r"^gpu_mem=16\s*$", text, re.M):
        return text
    text = re.sub(r"^(gpu_mem\w*=.*)$", r"#\1", text, flags=re.M)
    return text.rstrip("\n") + "\n\n[all]\ngpu_mem=16\n"


def setup(args):
    if not os.path.exists(CONFIG_TXT) or not glob.glob("/home/*/.local/bin/prusalink-manager"):
        sys.exit("This is not PrusaLink's multi-instance image on a Raspberry Pi, nothing changed.")

    # It may look for a modem on a new serial port, and opening the port resets the printer
    subprocess.run(["systemctl", "mask", "--now", "ModemManager.service"], check=True)
    print("ModemManager is off.")

    os.makedirs(os.path.dirname(STOP_LIMIT), exist_ok=True)
    write(STOP_LIMIT, STOP_LIMIT_CONF)
    write(ZRAM_UNIT, ZRAM_SERVICE)
    subprocess.run(["systemctl", "daemon-reload"], check=True)
    subprocess.run(["systemctl", "enable", "zram-swap.service"], check=True)
    print("Compressed swap in RAM is on.")
    print("A PrusaLink that hangs is stopped after 30 seconds when the Pi restarts.")

    if args.camera:
        print("Camera and its memory left as they are.")
    else:
        write(CONFIG_TXT, set_gpu_mem(read(CONFIG_TXT)))
        for _, _, path in instances():
            ini = parse_ini(path)
            if ini.getboolean("cameras", "auto_detect", fallback=True):
                text = read(path)
                if ini.has_option("cameras", "auto_detect"):
                    text = re.sub(r"^auto_detect\s*=.*$", "auto_detect = False", text, flags=re.M)
                elif ini.has_section("cameras"):
                    text = re.sub(r"^\[cameras\]\s*$", "[cameras]\nauto_detect = False", text, flags=re.M)
                else:
                    text = text.rstrip("\n") + "\n\n[cameras]\nauto_detect = False\n"
                write(path, text)
        print("Cameras are off, their memory is free for the printers.")

    if not instances():
        print("No printer is set up yet: plug them in, wait a minute and run this again.")
    print("Restart the Pi while no printer prints: sudo reboot")


# ---- status ----

def usb_printers():
    """(tty, USB serial number) of the Prusa boards on the USB"""
    found = []
    for tty in sorted(glob.glob("/sys/class/tty/ttyACM*")):
        usb = os.path.join(os.path.realpath(os.path.join(tty, "device")), "..")
        if read(os.path.join(usb, "idVendor")).strip() == PRUSA_VENDOR:
            found.append((os.path.basename(tty), read(os.path.join(usb, "serial")).strip()))
    return found


def process_of(config_path):
    for cmdline in glob.glob("/proc/[0-9]*/cmdline"):
        words = read(cmdline).split("\0")
        if config_path in words and any(w.endswith("/prusalink") for w in words):
            return cmdline.split("/")[2]
    return None


def cpu_seconds(pid):
    fields = read(f"/proc/{pid}/stat").rpartition(")")[2].split()
    return sum(map(int, fields[11:13])) / os.sysconf("SC_CLK_TCK") if fields else 0.0


def memory_mb(pid):
    match = re.search(r"^Pss:\s+(\d+)", read(f"/proc/{pid}/smaps_rollup"), re.M)
    return int(match.group(1)) / 1024 if match else 0.0


def status(_):
    plugged = usb_printers()
    known = instances()
    running = {number: process_of(path) for number, _, path in known}
    before = {n: cpu_seconds(pid) for n, pid in running.items() if pid}
    time.sleep(5)

    for number, serial, _ in known:
        tty = next((t for t, sn in plugged if sn == serial), None)
        line = f"printer {number}  {serial}  {tty or 'NOT PLUGGED IN'}"
        pid = running[number]
        if pid:
            load = max(0.0, cpu_seconds(pid) - before[number]) / 5 * 100
            line += f"  PrusaLink {memory_mb(pid):.0f} MB, {load:.0f} % of a core"
        else:
            line += "  PrusaLink NOT RUNNING"
        print(line)
    for tty, serial in plugged:
        if not VALID_SN.match(serial):
            print(f"{tty}: PrusaLink does not take the USB serial number '{serial}'")
        elif serial not in [sn for _, sn, _ in known]:
            print(f"{tty}: {serial} is not set up yet (takes up to a minute after it is plugged in)")
    if not plugged and not known:
        print("No printer found. Check the adapter, the hub's power and the cables.")

    mem = dict(re.findall(r"^(\w+):\s+(\d+)", read("/proc/meminfo"), re.M))
    mb = {k: int(v) // 1024 for k, v in mem.items()}
    print(f"RAM {mb['MemTotal']} MB, {mb['MemAvailable']} MB available; "
          f"swap used {mb['SwapTotal'] - mb['SwapFree']} MB; load {read('/proc/loadavg').split()[0]} of {os.cpu_count()}")
    try:
        throttled = subprocess.run(["vcgencmd", "get_throttled"], capture_output=True, text=True, check=True).stdout
        if int(throttled.strip().partition("=")[2], 16) & 0x10001:
            print("The Pi's supply voltage is or was too low: use a better power supply or cable.")
    except (OSError, subprocess.CalledProcessError, ValueError):
        pass


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    sub = commands.add_parser("setup")
    sub.add_argument("--camera", action="store_true", help="leave the camera and its memory alone")
    sub.set_defaults(run=setup)
    commands.add_parser("status").set_defaults(run=status)
    args = parser.parse_args()
    if os.geteuid() != 0:
        sys.exit("Run it with sudo.")
    args.run(args)


if __name__ == "__main__":
    main()
