# sheet.py <out.bmp> <columns> <a.bmp> <b.bmp>... : half-size contact sheet of 960x544 32-bit BMPs
import struct, sys
out, cols, files = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
rows = (len(files) + cols - 1) // cols; W, H = 480 * cols, 272 * rows
img = bytearray(W * H * 4)
for i, p in enumerate(files):
    try: d = open(p, 'rb').read()[54:]
    except OSError: continue
    for y in range(272):
        line = d[y * 2 * 3840:(y * 2 + 1) * 3840]
        half = b''.join(line[x:x + 4] for x in range(0, 3840, 8))
        o = ((i // cols * 272 + y) * W + i % cols * 480) * 4
        img[o:o + 1920] = half
h = b'BM' + struct.pack('<IIIIiiHHIIiiII', 54 + len(img), 0, 54, 40, W, -H, 1, 32, 0, len(img), 0, 0, 0, 0)
open(out, 'wb').write(h + img)
