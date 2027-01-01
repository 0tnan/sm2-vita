# velfcheck.py : loads ../sm2vita.velf where sm2vita-b.elf was linked, relocated as the
# console does, and compares both (only the import stubs and tables may differ)
import array, collections, struct
def segs(p):
    d = open(p, 'rb').read(); off = struct.unpack_from('<I', d, 28)[0]; n = struct.unpack_from('<H', d, 44)[0]
    return d, [struct.unpack_from('<8I', d, off + i * 32) for i in range(n)]
v, vs = segs('../sm2vita.velf'); b, bs = segs('../sm2vita-b.elf')
load = [s for s in vs if s[0] == 1]; want = [s for s in bs if s[0] == 1]
print('segments', [(hex(s[2]), hex(s[4]), hex(s[5])) for s in load], [(hex(s[2]), hex(s[4]), hex(s[5])) for s in want])
base = [s[2] for s in want]; mem = [bytearray(v[s[1]:s[1] + s[4]]) for s in load]
types = collections.Counter(); W = struct.Struct('<I'); H2 = struct.Struct('<2H')
for s in vs:
    if s[0] != 0x60000000: continue
    i, end = s[1], s[1] + s[4]
    while i < end:
        w0, w1 = struct.unpack_from('<2I', v, i); short = w0 & 15; sym = w0 >> 4 & 15; code = w0 >> 8 & 255; dat = w0 >> 16 & 15
        if short: off, add, code2 = w0 >> 20 | (w1 & 0xFFFFF) << 12, w1 >> 20, 0; i += 8
        else: add, off, code2, dist = w1, W.unpack_from(v, i + 8)[0], w0 >> 20 & 255, w0 >> 28; i += 12
        val = (0 if sym == 15 else base[sym]) + add & 0xFFFFFFFF
        for c, o in ((code, off),) + (((code2, off + dist * 2),) if code2 else ()):
            types[c] += 1; m = mem[dat]
            if c in (2, 38): W.pack_into(m, o, val)
            elif c in (43, 44):
                x = val >> 16 if c == 44 else val & 0xFFFF; W.pack_into(m, o, W.unpack_from(m, o)[0] & 0xFFF0F000 | (x & 0xF000) << 4 | x & 0xFFF)
            elif c in (47, 48):
                x = val >> 16 if c == 48 else val & 0xFFFF; h, l = H2.unpack_from(m, o)
                H2.pack_into(m, o, h & 0xFBF0 | x >> 12 | (x >> 11 & 1) << 10, l & 0x8F00 | (x >> 8 & 7) << 12 | x & 255)
print('relocations by type', dict(types))
for k in range(len(want)):
    a, c = bytes(mem[k]), b[want[k][1]:want[k][1] + want[k][4]]; n = min(len(a), len(c)); runs = []
    for o in range(0, n, 4096):
        if a[o:o + 4096] != c[o:o + 4096]:
            for q in range(o, min(o + 4096, n), 4):
                if a[q:q + 4] != c[q:q + 4]:
                    if runs and q - runs[-1][1] <= 64: runs[-1][1] = q + 4
                    else: runs.append([q, q + 4])
    print('segment %d: %d bytes compared, differences: %s' % (k, n, ', '.join('%08X-%08X' % (base[k] + x, base[k] + y) for x, y in runs[:12]) or 'none'), len(runs))
