#!/usr/bin/env python3
"""Draws the two fonts the on-board LCD uses and writes them as a C header.

    pip install pillow fonttools brotli
    python3 tools/make_lcd_font.py webapp/fonts firmware/main/lcd_font.h

The same typefaces as the web app: Assistant for text, League Spartan for the big count.
Each pixel is stored as 4 bits of coverage, so the edges stay smooth on the small screen.
The header is kept in the repository; run this only to change the sizes or the fonts.
"""
import io
import string
import sys

from fontTools.ttLib import TTFont
from fontTools.varLib import instancer
from PIL import Image, ImageDraw, ImageFont

src, out = sys.argv[1], sys.argv[2]

def load(name, weight, size):
    font = instancer.instantiateVariableFont(TTFont("%s/%s.woff2" % (src, name)), {"wght": weight})
    font.flavor = None
    buf = io.BytesIO()
    font.save(buf)
    buf.seek(0)
    return ImageFont.truetype(buf, size)

def build(ident, font, chars):
    ascent, descent = font.getmetrics()
    images = []
    for ch in chars:
        w = max(1, int(font.getlength(ch) + 0.999))
        im = Image.new("L", (w, ascent + descent), 0)
        ImageDraw.Draw(im).text((0, 0), ch, font=font, fill=255)
        images.append(im)
    # trim the rows no glyph uses
    top = min((im.getbbox() or (0, 999, 0, 0))[1] for im in images)
    bottom = max((im.getbbox() or (0, 0, 0, 0))[3] for im in images)
    height = bottom - top
    widths, offsets, data = [], [], bytearray()
    for im in images:
        im = im.crop((0, top, im.width, bottom))
        widths.append(im.width)
        offsets.append(len(data))
        px = [min(15, (v + 8) // 17) for v in im.tobytes()]
        if len(px) % 2:
            px.append(0)
        for i in range(0, len(px), 2):
            data.append(px[i] << 4 | px[i + 1])
    esc = "".join("\\" + c if c in '"\\' else c for c in chars)
    text = "static const uint8_t %s_w[] = {%s};\n" % (ident, ",".join(map(str, widths)))
    text += "static const uint16_t %s_o[] = {%s};\n" % (ident, ",".join(map(str, offsets)))
    text += "static const uint8_t %s_b[] = {" % ident
    for i in range(0, len(data), 32):
        text += "\n    " + ",".join(map(str, data[i:i + 32])) + ","
    text += "\n};\n"
    text += 'static const lcd_font_t %s = { "%s", %d, %s_w, %s_o, %s_b };\n\n' % (ident.upper(), esc, height, ident, ident, ident)
    return text, height, len(data)

ascii_chars = "".join(chr(c) for c in range(32, 127))
small, sh, sn = build("font_small", load("assistant", 600, 15), ascii_chars)
big, bh, bn = build("font_big", load("league-spartan", 700, 38), string.digits + "/")
with open(out, "w") as f:
    f.write("// Written by tools/make_lcd_font.py. Do not edit by hand.\n#pragma once\n#include <stdint.h>\n\n")
    f.write("// chars: the characters in the font, in order. Each pixel is 4 bits of coverage, high half first.\n")
    f.write("typedef struct { const char *chars; uint8_t height; const uint8_t *width; const uint16_t *offset; const uint8_t *bits; } lcd_font_t;\n\n")
    f.write(small)
    f.write(big)
print("small: %d px high, %d bytes; big: %d px high, %d bytes" % (sh, sn, bh, bn))
