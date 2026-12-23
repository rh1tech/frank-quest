#!/usr/bin/env python3
#
# FRANK Quest - the bench over the USB CDC console (a bench build: ./build.sh
# without hid), frank-carma's tools/play.py and console.py in one.
#
# Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
# https://github.com/rh1tech/frank-quest
# SPDX-License-Identifier: GPL-2.0-or-later
#
#   tools/fq.py STEP...
#     tap HID          press and release (hex usage: 28 Enter, 29 Esc, 52 Up,
#                      51 Down, 50 Left, 4f Right, 2c Space, 44 F11, 45 F12)
#     down HID / up HID
#     click X Y        a left click there (the game's pixels); rclick X Y
#     move X Y
#     wait SECONDS     the log meanwhile goes to stdout
#     until REGEX SECONDS
#     shot OUT.png     the screen, exactly (the 8-bit frame and its palette)
#     cmd LINE         any console command ("mem", "keys", "fps")
#     reset            ~RST~
#
# Port: $FQ_TTY, else the first Raspberry Pi CDC port that is not a probe.
import os, re, struct, sys, time, zlib

import serial
import serial.tools.list_ports


def find_port(wait=10.0):
    if os.environ.get("FQ_TTY"):
        return os.environ["FQ_TTY"]
    end = time.time() + wait
    while True:
        for p in serial.tools.list_ports.comports():
            if p.vid == 0x2E8A and p.pid != 0x000C:
                return p.device
        if time.time() > end:
            sys.exit("no USB CDC console (is a bench build running?)")
        time.sleep(0.25)


class Port:
    def __init__(self):
        self.dev = find_port()
        self.s = None
        self.buf = b""
        self.open()

    def open(self):
        try:
            self.s = serial.Serial(self.dev, 115200, timeout=0.05)
        except (serial.SerialException, OSError):
            self.s = None

    def read(self):
        if self.s is None:
            time.sleep(0.3)
            self.dev = find_port(30)
            self.open()
            return b""
        try:
            return self.s.read(65536)
        except (serial.SerialException, OSError):
            self.s = None
            return b""

    def write(self, data):
        for _ in range(40):
            if self.s is not None:
                try:
                    self.s.write(data)
                    self.s.flush()
                    return
                except (serial.SerialException, OSError):
                    self.s = None
            self.read()
        sys.exit("cannot write to " + self.dev)

    def pump(self, seconds, until=None, echo=True):
        end = time.time() + seconds
        seen = ""
        while time.time() < end:
            d = self.read()
            if not d:
                continue
            t = d.decode("latin-1").replace("\r", "")
            if echo:
                sys.stdout.write(t)
                sys.stdout.flush()
            seen += t
            if until and re.search(until, seen):
                return True
        return False


def png(path, w, h, pal, pix):
    raw = b"".join(b"\x00" + bytes(c for i in pix[y * w:(y + 1) * w] for c in pal[i * 3:i * 3 + 3]) for y in range(h))

    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


def shot(port, path, scale=2):
    port.read()
    port.write(b"~C shot~")
    data = ""
    end = time.time() + 30
    while time.time() < end and "SHOT END" not in data:
        d = port.read()
        if d:
            data += d.decode("latin-1")
    m = re.search(r"SHOT (\d+) (\d+)\r?\n(.*?)SHOT END", data, re.S)
    if not m:
        sys.exit("no shot")
    w, h = int(m.group(1)), int(m.group(2))
    lines = [l.strip() for l in m.group(3).splitlines() if l.strip()]
    pal = bytes.fromhex(lines[0])
    pix = bytes.fromhex("".join(lines[1:1 + h]))
    if scale > 1 and w < 640:
        big = bytearray()
        for y in range(h):
            row = bytes(c for c in pix[y * w:(y + 1) * w] for _ in range(scale))
            big += row * scale
        pix, w, h = bytes(big), w * scale, h * scale
    png(path, w, h, pal, pix)
    print("shot: " + path)


def main():
    port = Port()
    a = sys.argv[1:]
    i = 0
    while i < len(a):
        op = a[i]
        if op in ("tap", "down", "up"):
            line = {"tap": "tap %s", "down": "key %s 1", "up": "key %s 0"}[op] % a[i + 1]
            port.write(("~C %s~" % line).encode())
            port.pump(0.25)
            i += 2
        elif op in ("click", "rclick", "move"):
            line = {"click": "click %s %s", "rclick": "click %s %s r", "move": "move %s %s"}[op] % (a[i + 1], a[i + 2])
            port.write(("~C %s~" % line).encode())
            port.pump(0.25)
            i += 3
        elif op == "wait":
            port.pump(float(a[i + 1]))
            i += 2
        elif op == "until":
            ok = port.pump(float(a[i + 2]), a[i + 1])
            print("\n[until %s: %s]" % (a[i + 1], "found" if ok else "TIMEOUT"))
            i += 3
        elif op == "shot":
            shot(port, a[i + 1])
            i += 2
        elif op == "cmd":
            port.write(("~C %s~" % a[i + 1]).encode())
            port.pump(1.5)
            i += 2
        elif op == "reset":
            port.write(b"~RST~")
            time.sleep(1)
            i += 1
        else:
            sys.exit("unknown step " + op)


if __name__ == "__main__":
    main()
