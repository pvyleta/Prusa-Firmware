---
title: Several printers on one Raspberry Pi
---

# Several printers on one Raspberry Pi

[Home](index.md)

One Raspberry Pi Zero 2 W and a USB hub connect several MK3S and MK3.5ish printers to
[Prusa Connect](https://connect.prusa3d.com/). The Pi runs Prusa's own
[PrusaLink](https://github.com/prusa3d/Prusa-Link) in its
[multi-instance mode](https://github.com/prusa3d/Prusa-Link/blob/master/MULTIINSTANCE.md): one PrusaLink for each
printer. The printers need firmware 3.14.0 or newer, stock or MK3.5ish, and no setting on the printer.

> **Status: sim only.** PrusaLink 0.8.1 set up three simulated printers with the MK3.5ish release build and printed
> a file on all three at once. On a real Pi Zero 2 W the image, the setup and the web page work, but no printer has
> been connected to it yet, and neither has Prusa Connect. The hotspot is tested with simulated radios only.

## How many printers

- **Memory:** about 45 MB for each printer and 55 MB for the rest of PrusaLink (measured on a PC). By that, the
  Pi's 512 MB hold about five.
- **Processor:** the likely limit. A printer needs more of it the more G-code lines a second its print has, and the
  Pi has four cores. Start with two or three and look at `pi.py status` (below) during a detailed print: a PrusaLink
  close to 100 % of a core can starve its printer, which then stutters.

If it is not enough, the same SD card works in a Raspberry Pi 3 or 4.

## Before you connect a printer

- **Restarting the Pi, or plugging a printer in, resets the printer.** That ends its print, also one from the
  printer's own SD card. Only do it while nothing prints.
- **An SD card print may not continue after a power failure** while the printer is connected: when the Pi comes
  back, it resets the printer.
- PrusaLink prints text G-code: turn off *Supports binary G-code* in PrusaSlicer.

## What you need

- Raspberry Pi Zero 2 W with its power supply, and a micro SD card of 8 GB or more
- a micro USB to USB-A adapter (OTG), for the Pi's port marked **USB**, not **PWR IN**
- a USB hub with its own power supply, and a USB-B cable for each printer

## Setting it up

1. Install [Raspberry Pi Imager](https://www.raspberrypi.com/software/) 2 and download
   [`prusalink-zero.rpi-imager-manifest`](https://github.com/pvyleta/Prusa-Firmware/raw/MK3/utils/prusalink/prusalink-zero.rpi-imager-manifest).
   Open the file: Imager then offers Prusa's image with its settings for Wi-Fi and login. (With *Use custom* it
   would write the image without them.)
2. In the settings, enter the host name `prusalink`, a user name and password, your Wi-Fi (2.4 GHz) and turn on SSH.
   Write the card.
3. Put the card in the Pi, connect the hub and the power, and wait up to 10 minutes for the first start.
4. Plug the printers in one by one, a minute apart. They are numbered in this order, and each keeps its number,
   whichever port of the hub it is in later.
5. On your computer, log in with `ssh <user>@prusalink.local` and run:

   ```
   curl -LO https://github.com/pvyleta/Prusa-Firmware/raw/MK3/utils/prusalink/pi.py
   sudo python3 pi.py setup
   sudo reboot
   ```

   It turns off a modem service that may open, and so reset, a printer that is plugged in, adds compressed
   swap in RAM, keeps a hanging PrusaLink from blocking a restart of the Pi, and turns off cameras to save memory
   (`setup --camera` keeps them).
6. Open `http://prusalink.local`, pick a printer and go through its wizard, which also adds it to Prusa Connect.
   Do this for each printer.

## More Wi-Fi networks, and a hotspot

If the Pi moves between places, save each network once. It joins whichever is in range (2.4 GHz only, and none with
a login page, as in hotels):

```
sudo python3 pi.py wifi --add "Name of the network"
sudo python3 pi.py wifi --hotspot on
```

With the hotspot on, the Pi opens its own network, named like the Pi (`prusalink`), when it has been without a known
one for about a minute. You choose its password. Join it and open `http://10.42.0.1`. It has no internet, so PrusaLink
works there but Prusa Connect does not. The Pi cannot look for networks while it is the hotspot: when nobody is
connected to it, it closes it for about a minute every five minutes to look again.

`pi.py wifi` lists the networks, `--remove NAME` forgets one and `--hotspot off` turns the hotspot off.

## Checking it

`sudo python3 pi.py status` lists each printer with its port, and the memory and processor time of its PrusaLink. It
also names printers PrusaLink cannot use (it only takes serial numbers that start with `CZPX`), and tells
when the Pi's power supply is too weak.

To start over with no printers (this deletes the uploaded files too):

```
sudo PYTHONPATH="$(python3 -m site --user-site)" ~/.local/bin/prusalink-manager clean
sudo reboot
```
