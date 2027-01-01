#!/usr/bin/env python3
"""The images of the bubble when there is no cover at hand: the title in the letters of the settings page, nothing of the
game. Files that exist are left alone.     python3 -I simples.py <sce_sys folder>"""
import os, re, struct, sys, zlib
P = os.path.dirname(os.path.abspath(__file__))
t = open(P + "/../src/menu_font.h").read()
GLYPHS = {int(x[0]): list(map(int, x[1:])) for x in re.findall(r"\{(\d+),(-?\d+),(-?\d+),(\d+),(\d+),(\d+),(\d+)\}", re.search(r"menuTitle\[\] = \{(.*?)\};", t, re.S)[1])}
BITS = bytes(map(int, re.search(r"menuTitleBits\[\] = \{([\d,\s]*)\}", t)[1].split(",")))


def image(w, h, lines, scale):
    """8 bits with a palette, the only PNG that the home screen takes: 0-127 the background, from blue to red; 128-255 to white"""
    px = [bytearray(min(127, (x * 70 // w + y * 57 // h)) for x in range(w)) for y in range(h)]
    step = int(34 * scale)
    for k, line in enumerate(lines):
        width = sum(GLYPHS[ord(c)][4] for c in line) * scale
        pen, base = (w - width) / 2, (h - step * len(lines)) / 2 + step * k + 26 * scale
        for c in line:
            left, top, gw, gh, advance, at = GLYPHS[ord(c)]
            row = (gw + 1) // 2
            for y in range(int(gh * scale)):
                for x in range(int(gw * scale)):
                    u, v = int(x / scale), int(y / scale)
                    a = BITS[at + v * row + u // 2] >> (0 if u & 1 else 4) & 15
                    X, Y = int(pen + left * scale + x), int(base - top * scale + y)
                    if a and 0 <= X < w and 0 <= Y < h: px[Y][X] = max(px[Y][X], 128 + a * 8 + 7)
            pen += advance * scale
    dark, red = (10, 16, 44), (120, 14, 26)
    pal = [tuple(a + (b - a) * i // 127 for a, b in zip(dark, red)) for i in range(128)] + [tuple(40 + 215 * i // 127 for _ in range(3)) for i in range(128)]
    part = lambda n, d: struct.pack(">I", len(d)) + n + d + struct.pack(">I", zlib.crc32(n + d))
    return b"\x89PNG\r\n\x1a\n" + part(b"IHDR", struct.pack(">2I5B", w, h, 8, 3, 0, 0, 0)) + part(b"PLTE", bytes(v for c in pal for v in c)) + part(b"IDAT", zlib.compress(b"".join(b"\0" + bytes(r) for r in px), 9)) + part(b"IEND", b"")


for name, w, h, lines, scale in (("icon0.png", 128, 128, ["SM", "2"], 1.7), ("pic0.png", 960, 544, ["SPIDER-MAN 2"], 2.6),
                                 ("livearea/contents/bg.png", 840, 500, ["SPIDER-MAN 2"], 2.3), ("livearea/contents/startup.png", 280, 158, ["JOUER"], 1.4)):
    p = os.path.join(sys.argv[1], name)
    if not os.path.exists(p):
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, "wb").write(image(w, h, lines, scale))
        print(name)
