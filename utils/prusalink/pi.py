#!/usr/bin/env python3
"""Several printers on one Raspberry Pi Zero 2 W with PrusaLink (docs/prusalink.md).

Runs on the Pi, on Prusa's multi-instance image. Needs nothing but its Python.

  sudo python3 pi.py setup    make room in the 512 MB of RAM and keep other programs off the printers' ports.
                              Safe to run again. --camera leaves the camera and its memory alone.
  sudo python3 pi.py status   which printers are plugged in, which PrusaLink runs for which, memory and load
  sudo python3 pi.py wifi     the Wi-Fi networks the Pi knows: --add NAME (asks for its password), --remove NAME.
                              --hotspot on|off: open an own Wi-Fi network when none of them is in range
"""
import argparse
import configparser
import getpass
import glob
import os
import re
import signal
import socket
import subprocess
import sys
import time

CONFIG_TXT = "/boot/firmware/config.txt"
INSTANCES = "/etc/prusalink/multi_instance.ini"
ZRAM_UNIT = "/etc/systemd/system/zram-swap.service"
STOP_LIMIT = "/etc/systemd/system/rc-local.service.d/stop-limit.conf"
HOTSPOT = "pi-hotspot"  # the name of its NetworkManager connection
HOTSPOT_SCRIPT = "/usr/local/sbin/wifi-hotspot"
HOTSPOT_UNIT = "/etc/systemd/system/wifi-hotspot.service"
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

# NetworkManager joins the known networks by itself. This only opens the hotspot when there is none, and closes it
# now and then to look again, because the Pi's one radio does not look for networks while it is the hotspot
HOTSPOT_LOOP = """#!/bin/sh
# Written by pi.py wifi --hotspot on
offline=0
unused=0
while sleep 10; do
  if [ "$(cat /sys/class/net/wlan0/operstate)" != up ]; then
    unused=0
    offline=$((offline + 1))
    if [ $offline -ge 6 ]; then
      nmcli connection up pi-hotspot && offline=0
    fi
  elif iw dev wlan0 info | grep -q 'type AP'; then
    offline=0
    unused=$((unused + 1))
    if iw dev wlan0 station dump | grep -q ^Station; then
      unused=0
    fi
    if [ $unused -ge 30 ]; then
      nmcli connection down pi-hotspot
      unused=0
    fi
  else
    offline=0
    unused=0
  fi
done
"""
HOTSPOT_SERVICE = """[Unit]
Description=Hotspot when no known Wi-Fi network is in range
After=NetworkManager.service

[Service]
ExecStart=/usr/local/sbin/wifi-hotspot
StandardOutput=null
Restart=always
RestartSec=10

[Install]
WantedBy=multi-user.target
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


# ---- wifi ----

def nmcli(*args, check=True):
    done = subprocess.run(["nmcli", *args], stdout=subprocess.PIPE, text=True, check=False)
    if check and done.returncode:
        sys.exit("NetworkManager did not take it.")
    return done.stdout


def wifi_connections():
    """{NetworkManager's uuid: (network name, True for the hotspot)}"""
    found = {}
    for line in nmcli("-t", "-f", "UUID,TYPE", "connection", "show").splitlines():
        uuid, _, kind = line.partition(":")
        if kind == "802-11-wireless":
            ssid, mode = nmcli("-g", "802-11-wireless.ssid,802-11-wireless.mode", "-e", "no",
                               "connection", "show", uuid).splitlines()[:2]
            found[uuid] = (ssid, mode == "ap")
    return found


def saved_as(ssid):
    return [uuid for uuid, (network, is_hotspot) in wifi_connections().items() if network == ssid and not is_hotspot]


def hotspots():
    return [uuid for uuid, (_, is_hotspot) in wifi_connections().items() if is_hotspot]


def ask_password(network, may_be_empty):
    while True:
        password = getpass.getpass(f"Password of {network}{' (empty: an open network)' if may_be_empty else ''}: ")
        if not password and may_be_empty:
            return password
        # WPA2 takes 8 to 63 printable ASCII characters
        if re.fullmatch(r"[ -~]{8,63}", password) and password == getpass.getpass("Again: "):
            return password
        print("The two must be the same, 8 to 63 characters, without accents.")


def wifi_add(ssid):
    password = ask_password(ssid, may_be_empty=True)
    old = saved_as(ssid)
    security = ["wifi-sec.key-mgmt", "wpa-psk", "wifi-sec.psk", password] if password else []
    nmcli("connection", "add", "type", "wifi", "ifname", "wlan0", "con-name", ssid, "ssid", ssid, *security)
    # Last, because it may cut the connection this runs over
    for uuid in old:
        nmcli("connection", "delete", uuid)
    print(f"{ssid} is saved. The Pi joins it when it is in range and it has no other network.")


def hotspot_on():
    ssid = socket.gethostname()
    password = ask_password(f"the hotspot {ssid}, to choose now", may_be_empty=False)
    old = hotspots()
    write(HOTSPOT_SCRIPT, HOTSPOT_LOOP)
    os.chmod(HOTSPOT_SCRIPT, 0o755)
    write(HOTSPOT_UNIT, HOTSPOT_SERVICE)
    subprocess.run(["systemctl", "daemon-reload"], check=True)
    # Without "pmf disable" and with other ciphers many phones cannot join the hotspot of a Raspberry Pi
    nmcli("connection", "add", "type", "wifi", "ifname", "wlan0", "con-name", HOTSPOT, "autoconnect", "no",
          "ssid", ssid, "802-11-wireless.mode", "ap", "802-11-wireless.band", "bg", "802-11-wireless.channel", "6",
          "wifi-sec.key-mgmt", "wpa-psk", "wifi-sec.proto", "rsn", "wifi-sec.pairwise", "ccmp",
          "wifi-sec.group", "ccmp", "wifi-sec.pmf", "disable", "wifi-sec.psk", password,
          "ipv4.method", "shared", "ipv4.addresses", "10.42.0.1/24", "ipv6.method", "disabled")
    # Only once the new one is there: the old one may be the only way to reach the Pi
    for uuid in old:
        nmcli("connection", "delete", uuid)
    subprocess.run(["systemctl", "enable", "wifi-hotspot.service"], check=True)
    subprocess.run(["systemctl", "restart", "wifi-hotspot.service"], check=True)
    print(f"After a minute without a known network the Pi opens the hotspot {ssid}: http://10.42.0.1")


def hotspot_off():
    if os.path.exists(HOTSPOT_UNIT):
        subprocess.run(["systemctl", "disable", "--now", "wifi-hotspot.service"], check=True)
        os.remove(HOTSPOT_UNIT)
    for uuid in hotspots():
        nmcli("connection", "delete", uuid)


def wifi(args):
    # Goes on when a change cuts the SSH connection it was started from
    signal.signal(signal.SIGHUP, signal.SIG_IGN)
    if args.add:
        wifi_add(args.add)
    if args.remove:
        known = saved_as(args.remove)
        if not known:
            sys.exit(f"The Pi does not know a network {args.remove}.")
        for uuid in known:
            nmcli("connection", "delete", uuid)
    if args.hotspot == "on":
        hotspot_on()
    elif args.hotspot == "off":
        hotspot_off()

    active = nmcli("-t", "-f", "UUID", "connection", "show", "--active").split()
    for uuid, (ssid, is_hotspot) in wifi_connections().items():
        print(f"{'hotspot' if is_hotspot else 'network'}  {ssid}{'  (in use)' if uuid in active else ''}")
    if not hotspots():
        print("The hotspot is off.")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    sub = commands.add_parser("setup")
    sub.add_argument("--camera", action="store_true", help="leave the camera and its memory alone")
    sub.set_defaults(run=setup)
    commands.add_parser("status").set_defaults(run=status)
    sub = commands.add_parser("wifi")
    sub.add_argument("--add", metavar="NAME", help="save a network, or its new password")
    sub.add_argument("--remove", metavar="NAME", help="forget a network")
    sub.add_argument("--hotspot", choices=["on", "off"], help="own network when no known one is in range")
    sub.set_defaults(run=wifi)
    args = parser.parse_args()
    if os.geteuid() != 0:
        sys.exit("Run it with sudo.")
    args.run(args)


if __name__ == "__main__":
    main()
