#!/usr/bin/env python3
"""Generate the MIDP system fonts (files/fonts/*.fnt) from DejaVu Sans.

Output is Flint's native bitmap-font format (espjvm/flintjvm/native/draw: Font / CharInfo),
rendered 1-bit so flint.drawing.Graphics.drawString can blit it natively:

    u32  header      count | spaceWidth << 16 | lineHeight << 24
    u32  offset[count]          byte offset of each glyph, sorted by code point
    glyph (4-byte aligned):
         u32 unicode, u8 width, u8 height, i8 yOffset, bitmap (LSB-first, row-major, width*height bits)

The renderer advances width + max(spaceWidth/4, 1) per glyph, so spaceWidth is 4 (1 px gap) and
each glyph's width is its advance minus that pixel. Charset: ASCII, Latin-1, Cyrillic (incl.
Kazakh/Ukrainian letters). DejaVu: Bitstream Vera license (see third_party/dejavu/LICENSE).

    python3 tools/make_fonts.py          # rewrites files/fonts/
"""
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "files", "fonts")
TTF = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
TTF_BOLD = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"

# MIDP size -> pixel size (240x320 phones: small ~13, medium ~16, large ~19 px lines)
SIZES = {"s": 11, "m": 13, "l": 16}
CHARS = list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) + list(range(0x400, 0x530)) + \
        [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026, 0x20AC, 0x2116, 0x2122]
GAP = 1
SPACE_FIELD = 4 * GAP


def glyph(font, ch, ascent, line):
    adv = int(round(font.getlength(ch)))
    w = max(1, adv - GAP)
    if ch == " ":
        return w, 0, 0, b""
    img = Image.new("L", (w + 8, line + 4), 0)
    ImageDraw.Draw(img).text((0, 0), ch, font=font, fill=255, anchor="la")
    rows = []
    for y in range(line):
        rows.append([1 if img.getpixel((x, y)) >= 110 else 0 for x in range(w)])
    ink = [y for y, r in enumerate(rows) if any(r)]
    if not ink:
        return w, 0, 0, b""
    y0, y1 = ink[0], ink[-1]
    bits = []
    for y in range(y0, y1 + 1):
        bits.extend(rows[y])
    data = bytearray((len(bits) + 7) // 8)
    for i, b in enumerate(bits):
        if b:
            data[i >> 3] |= 1 << (i & 7)
    return w, y1 - y0 + 1, y0, bytes(data)


def build(path, px):
    font = ImageFont.truetype(path, px)
    ascent, descent = font.getmetrics()
    line = ascent + descent
    glyphs = []
    for cp in CHARS:
        ch = chr(cp)
        if font.getmask(ch).getbbox() is None and ch != " " and cp != 0xA0:
            continue                                   # not in the font
        glyphs.append((cp,) + glyph(font, ch, ascent, line))
    count = len(glyphs)
    header = struct.pack("<I", count | (SPACE_FIELD << 16) | (line << 24))
    body = bytearray()
    offsets = []
    base = 4 + 4 * count
    for cp, w, h, yoff, data in glyphs:
        while (base + len(body)) % 4:
            body.append(0)
        offsets.append(base + len(body))
        body += struct.pack("<IBBb", cp, w, h, yoff) + data
    return header + struct.pack("<%dI" % count, *offsets) + bytes(body), count, line, ascent


def main():
    os.makedirs(OUT, exist_ok=True)
    for key, px in SIZES.items():
        for bold, ttf in (("", TTF), ("b", TTF_BOLD)):
            blob, n, line, asc = build(ttf, px)
            name = os.path.join(OUT, key + bold + ".fnt")
            with open(name, "wb") as f:
                f.write(blob)
            print("%-24s %3d glyphs  line %2d  ascent %2d  %6d bytes" % (os.path.relpath(name, ROOT), n, line, asc, len(blob)))


if __name__ == "__main__":
    sys.exit(main())
