# diffbox.py <a.bmp> <b.bmp> <out.bmp> : where two 960x544 pictures differ (a, b, difference x4), cropped
import struct, sys
a, b = (open(p, 'rb').read()[54:] for p in sys.argv[1:3]); W = 960; H = 544
d = [[max(abs(a[k + c] - b[k + c]) for c in range(3)) for k in range(y * W * 4, (y + 1) * W * 4, 4)] for y in range(H)]
ys = [y for y in range(H) if max(d[y]) > 2]; xs = [x for x in range(W) if any(d[y][x] > 2 for y in ys)]
if not ys: sys.exit('identical')
x0, x1, y0, y1 = max(min(xs) - 20, 0), min(max(xs) + 20, W), max(min(ys) - 20, 0), min(max(ys) + 20, H)
print('x %d-%d y %d-%d' % (min(xs), max(xs), min(ys), max(ys)))
rows = [p[(y * W + x0) * 4:(y * W + x1) * 4] for p in (a, b) for y in range(y0, y1)]
rows += [b''.join(bytes([min(v * 4, 255)] * 3 + [255]) for v in d[y][x0:x1]) for y in range(y0, y1)]
w, h, body = x1 - x0, len(rows), b''.join(rows)
open(sys.argv[3], 'wb').write(b'BM' + struct.pack('<IIIIiiHHIIIIII', 54 + len(body), 0, 54, 40, w, -h, 1, 32, 0, len(body), 0, 0, 0, 0) + body)
