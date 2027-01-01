# merge.py <out> <raw...> : every distinct block once
import struct, sys
seen, n, size = set(), [0, 0, 0, 0], 0
with open(sys.argv[1], 'wb') as out:
    for p in sys.argv[2:]:
        d = open(p, 'rb').read(); i = 0; new = 0
        while i + 16 <= len(d):
            kind, begin, hints, count = struct.unpack_from('<4I', d, i)
            r = d[i:i + 16 + count * 4]
            if len(r) < 16 + count * 4: break
            i += len(r)
            key = r if kind & 15 in (0, 3) else r[:4] + r[8:]  # VU code does not depend on its address
            if key in seen: continue
            seen.add(key); out.write(r); n[kind & 15] += 1; new += 1; size += count * 4
        print(p, len(d) // 1024, 'KB,', new, 'new blocks')
print('IOP %d, VU0 %d, VU1 %d, EE %d blocks, %d KB of instructions' % (*n, size // 1024))
