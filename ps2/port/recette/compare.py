#!/usr/bin/env python3
"""Two builds of the port: is it the same program? Compares what is loaded in memory (not the debug information), the
build number apart: it is a hash of the object files, which hold the paths of the folder.

    python3 -I compare.py <a.elf> <b.elf> [<a jit.bin> <b jit.bin>]"""
import re, struct, sys


def segments(p):
    d = open(p, "rb").read(); ph, n = struct.unpack_from("<I", d, 0x1C)[0], struct.unpack_from("<H", d, 0x2C)[0]; out = []
    for i in range(n):
        t, o, va, _, fs, ms, fl = struct.unpack_from("<7I", d, ph + i * 32)
        if t == 1: out.append((va, ms, d[o:o + fs]))
    return out


ids = []
def without_id(b):
    m = re.findall(rb"(?<![0-9a-f])[0-9a-f]{32}(?![0-9a-f])", b)
    ids.extend(m)
    for x in m: b = b.replace(x, b"#" * 32)
    return b


r = 0
a, b = segments(sys.argv[1]), segments(sys.argv[2])
print("segments:", [(hex(v), m, len(c)) for v, m, c in a], "/", [(hex(v), m, len(c)) for v, m, c in b])
for (va, ma, ca), (vb, mb, cb) in zip(a, b):
    ca, cb = without_id(ca), without_id(cb)
    df = [i for i in range(0, min(len(ca), len(cb)), 4) if ca[i:i + 4] != cb[i:i + 4]]
    same = (va, ma, ca) == (vb, mb, cb); r |= not same
    print("%08X: %d bytes, %s" % (va, len(ca), "the same" if same else "DIFFERENT: %d words, first %s" % (len(df), [hex(va + i) for i in df[:6]])))
if len(sys.argv) > 4:
    ca, cb = (open(p, "rb").read() for p in sys.argv[3:5])
    for x in set(ids): ca, cb = ca.replace(x, b"#" * 32), cb.replace(x, b"#" * 32)
    print("jit.bin: %d / %d bytes, %s" % (len(ca), len(cb), "the same" if ca == cb else "DIFFERENT")); r |= ca != cb
sys.exit(r)
