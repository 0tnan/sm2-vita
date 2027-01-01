# zoom.py <out.bmp> <x> <y> <w> <h> <factor> <a.bmp> [b.bmp...] : the same area of 960x544 pictures, side by side
import struct, sys
x, y, w, h, z = map(int, sys.argv[2:7]); ps = [open(p, 'rb').read()[54:] for p in sys.argv[7:]]; rows = []
for j in range(y, y + h):
    r = b''.join(b''.join(p[(j * 960 + i) * 4:(j * 960 + i) * 4 + 4] * z for i in range(x, x + w)) + b'\xff\0\xff\xff' * 6 for p in ps); rows += [r] * z
b = b''.join(rows); open(sys.argv[1], 'wb').write(b'BM' + struct.pack('<IIIIiiHHIIIIII', 54 + len(b), 0, 54, 40, len(rows[0]) // 4, -len(rows), 1, 32, 0, len(b), 0, 0, 0, 0) + b)
