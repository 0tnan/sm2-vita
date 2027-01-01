"""python -I calls.py <prof.bin> <symbols> [n]: how many times each translated EE function is entered per vblank"""
import struct, sys
from collections import Counter
d = open(sys.argv[1], "rb").read(); n = int(sys.argv[3]) if len(sys.argv) > 3 else 45
sy = {}
for l in open(sys.argv[2], errors="replace"):
    p = l.rstrip("\n").split(" ", 2)
    if len(p) == 3 and p[0] and p[1] in "tTwW": sy[int(p[0], 16) & ~1] = p[2]
vb, th = struct.unpack_from("<2I", d, 0); o = 8; c = Counter()
for _ in range(th):
    tid, k = struct.unpack_from("<2I", d, o); o += 8
    for _ in range(k):
        a, sz, cnt = struct.unpack_from("<3I", d, o); o += 12 + (sz & ~1)
        if a in sy: c[sy[a]] += cnt
for f, k in [x for x in c.most_common() if (x[0].startswith("f_") or len(sys.argv) > 4)][:n]: print("%10.1f  %s" % (k / vb, f[:110]))
