# (replaced by images/build.sh since 0.55) LiveArea pictures of the VPK: a skyline at dusk, home-made, 8-bit palette PNG
# (the Vita's installer refuses anything else).
import math, struct, zlib, random, os
D = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'sce_sys')
def png(path, w, h, px, pal):
    raw = b''.join(b'\0' + bytes(px[y * w:(y + 1) * w]) for y in range(h))
    def c(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 3, 0, 0, 0)) +
        c(b'PLTE', b''.join(bytes(p) for p in pal)) + c(b'IDAT', zlib.compress(raw, 9)) + c(b'IEND', b''))
# palette: 0-63 sky, 64-79 far towers, 80-95 near towers, 96 lit window, 97 dark window, 98 line
sky = [tuple(int(a + (b - a) * i / 63) for a, b in zip((22, 18, 52), (236, 120, 84))) for i in range(64)]
pal = sky + [(58 + i // 2, 40 + i // 2, 78) for i in range(16)] + [(20 + i // 3, 16 + i // 3, 34) for i in range(16)] + [(255, 206, 120), (34, 28, 52), (240, 240, 250)]
def scene(w, h, seed):
    r = random.Random(seed); px = bytearray(w * h)
    for y in range(h):
        for x in range(w):
            v = y / h * 74 + ((x * 7 + y * 13) % 5) / 5
            px[y * w + x] = min(63, int(v))
    def towers(base, lo, hi, tw, win):
        x = 0
        while x < w:
            t = max(4, int(w * r.uniform(*tw))); top = int(h * (1 - r.uniform(lo, hi)))
            for yy in range(top, h):
                for xx in range(x, min(w, x + t)): px[yy * w + xx] = base + 6
            if win:
                s = max(3, w // 60)
                for yy in range(top + s, h - s, 2 * s):
                    for xx in range(x + s, min(w, x + t) - s, 2 * s):
                        c = 96 if r.random() < 0.35 else 97
                        for a in range(s - 1):
                            for b in range(s - 1):
                                if xx + b < w: px[(yy + a) * w + xx + b] = c
            x += t
    towers(64, 0.25, 0.55, (0.06, 0.12), False)
    towers(80, 0.12, 0.42, (0.10, 0.20), True)
    # a line swung between two roofs
    for i in range(4 * w):
        u = i / (4 * w); x = int(u * w); y = int(h * (0.18 + 0.9 * (u - 0.45) ** 2 * 1.2))
        for d in range(max(1, h // 130)):
            if 0 <= y + d < h: px[(y + d) * w + x] = 98
    return px
os.makedirs(D + '/livearea/contents', exist_ok=True)
png(D + '/icon0.png', 128, 128, scene(128, 128, 5), pal)
png(D + '/pic0.png', 960, 544, scene(960, 544, 8), pal)
png(D + '/livearea/contents/bg.png', 840, 500, scene(840, 500, 3), pal)
png(D + '/livearea/contents/startup.png', 280, 158, scene(280, 158, 11), pal)
open(D + '/livearea/contents/template.xml', 'w').write('''<?xml version="1.0" encoding="utf-8"?>
<livearea style="a1" format-ver="01.00" content-rev="1">
  <livearea-background><image>bg.png</image></livearea-background>
  <gate><startup-image>startup.png</startup-image></gate>
</livearea>
''')
