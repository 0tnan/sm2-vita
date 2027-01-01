"""Tile framebuffer captures (32-bit BMP, any size) into one half-size BMP.
Usage: python3 sheet.py out.bmp cols in1.bmp in2.bmp ..."""
import struct, sys

def load(path):
    d = open(path, "rb").read()
    off, = struct.unpack_from("<I", d, 10)
    w, h = struct.unpack_from("<ii", d, 18)
    return w, abs(h), d[off:]

out, cols, files = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
imgs = [load(f) for f in files]
cw, ch = max(i[0] for i in imgs) // 2, max(i[1] for i in imgs) // 2
rows = (len(imgs) + cols - 1) // cols
W, H = cw * cols, ch * rows
canvas = bytearray(W * H * 4)
for n, (w, h, px) in enumerate(imgs):
    ox, oy = (n % cols) * cw, (rows - 1 - n // cols) * ch   # bottom-up rows
    for y in range(h // 2):
        src = (2 * y) * w * 4
        dst = ((oy + y) * W + ox) * 4
        for x in range(w // 2):
            s = src + 2 * x * 4
            canvas[dst + 4 * x:dst + 4 * x + 4] = px[s:s + 4]
hdr = b"BM" + struct.pack("<IHHI", 54 + len(canvas), 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, W, H, 1, 32, 0, len(canvas), 0, 0, 0, 0)
open(out, "wb").write(hdr + canvas)
