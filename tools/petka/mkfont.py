#!/usr/bin/env python3
"""FRANK Quest: the letters of src/engines/petka (code page 1251, 1 bit).

    python3 tools/petka/mkfont.py      -> src/engines/petka/font_data.h

Inter Medium and SemiBold (fonts/, SIL OFL 1.1), rendered without grey: the
texts are drawn in a palette that belongs to the game's pictures.
SPDX-License-Identifier: GPL-2.0-or-later
"""
import os
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")


def font(name, ttf, size, out):
    f = ImageFont.truetype(os.path.join(ROOT, "fonts", ttf), size)
    asc, desc = f.getmetrics()
    top, height = 1, asc + desc - 1
    widths, rows = [], []
    for c in range(32, 256):
        ch = bytes([c]).decode("cp1251", "replace")
        if ch in "\ufffd\xa0\xad":
            ch = " " if ch != "\xad" else "-"
        w = max(1, round(f.getlength(ch)))
        im = Image.new("1", (32, height), 0)
        d = ImageDraw.Draw(im)
        d.fontmode = "1"
        d.text((0, -top), ch, font=f, fill=1)
        ink = im.getbbox()
        if ink and ink[2] > w:
            w = ink[2]
        widths.append(min(w, 32))
        for y in range(height):
            rows.append(sum(1 << (31 - x) for x in range(32) if im.getpixel((x, y))))
    out.append("#define FONT_%s_HEIGHT %d" % (name.upper(), height))
    out.append("static const byte s_%sWidths[224] = {" % name)
    out += ["\t" + ", ".join(map(str, widths[i:i + 16])) + "," for i in range(0, 224, 16)]
    out.append("};\nstatic const uint32 s_%sRows[224 * %d] = {" % (name, height))
    out += ["\t" + ", ".join("0x%08X" % v for v in rows[i:i + 8]) + "," for i in range(0, len(rows), 8)]
    out.append("};\n")


out = ["// tools/petka/mkfont.py made this from Inter 4.1 (SIL Open Font License 1.1, fonts/OFL.txt)", ""]
font("text", "Inter-SemiBold.ttf", 18, out)
font("small", "Inter-Medium.ttf", 15, out)
with open(os.path.join(ROOT, "src", "engines", "petka", "font_data.h"), "w") as f:
    f.write("\n".join(out))
