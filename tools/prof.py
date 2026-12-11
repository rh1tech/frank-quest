#!/usr/bin/env python3
#
# FRANK Quest - profiles a core on the bench (frank-carma's tools/prof.py):
# "~C prof~" (core 0) or "~C prof1~" (core 1), the PROF BEGIN..PROF END dump
# of 4096 sampled PCs read from the console, turned into a per-function table
# with the ELF's symbols.
#
# Copyright (c) 2026 Mikhail Matveev <xtreme@rh1.tech>
# https://github.com/rh1tech/frank-quest
# SPDX-License-Identifier: GPL-2.0-or-later
#
#   tools/prof.py [0|1] [ELF] [TOP] [US]
import bisect, glob, os, re, subprocess, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fq

core = sys.argv[1] if len(sys.argv) > 1 else "0"
elf = sys.argv[2] if len(sys.argv) > 2 and sys.argv[2] else glob.glob("build/m2/m2_frank-quest_*.elf")[0]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 40
us = sys.argv[4] if len(sys.argv) > 4 else "500"

syms = []
for line in subprocess.run(["arm-none-eabi-nm", "-n", "-S", "-C", "--defined-only", elf],
                           capture_output=True, text=True).stdout.splitlines():
    p = line.split(None, 3)
    if len(p) == 4 and p[2] in "tTwW":
        syms.append((int(p[0], 16), int(p[1], 16), p[3]))
syms.sort()
addrs = [s[0] for s in syms]


def name_of(a):
    i = bisect.bisect_right(addrs, a) - 1
    if i >= 0:
        start, size, name = syms[i]
        if start <= a < start + max(size, 2):
            return name
    return "?%08x" % a


port = fq.Port()
port.read()
port.write(("~C %s %s~" % ("prof1" if core == "1" else "prof", us)).encode())
data = ""
end = time.time() + 30
while time.time() < end and "PROF END" not in data:
    d = port.read()
    if d:
        data += d.decode("latin-1")
m = re.search(r"PROF BEGIN \d+\r?\n(.*?)PROF END", data, re.S)
if not m:
    sys.exit("no profile")
pcs = [int(x, 16) for x in m.group(1).split()]
funcs = {}
for a in pcs:
    n = name_of(a & ~1)
    funcs[n] = funcs.get(n, 0) + 1
total = len(pcs)
for n, c in sorted(funcs.items(), key=lambda kv: -kv[1])[:top]:
    print("%5.1f%%  %s" % (100.0 * c / total, n[:110]))
