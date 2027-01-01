import struct, sys
sys.path.insert(0, '.')
exec(open('stats.py').read().split('tot_v = ')[0])
from collections import Counter
cnt = Counter(); pos_hist = Counter(); tot = 0; consts = Counter()
for f in sys.argv[1:]:
    data = open(f, 'rb').read()
    for r in range(len(data) // CAP):
        raw = data[r * CAP:(r + 1) * CAP]
        addr, mem, bl = batches(raw)
        for b in bl:
            n = mem[b * 4] & 0x7FFF
            for k in range(n):
                w = mem[(b + 3 + 3 * k) * 4 + 3]
                a = (w >> 15) & 1
                cnt[a] += 1; tot += 1
                if a: pos_hist['first2' if k < 2 else 'mid'] += 1
            # registers that feed the constants
            regs = raw[OFF_REGS_IN:OFF_REGS_IN + 32 * 16]
            key = bytes(regs[2*16:10*16]) + bytes(regs[11*16:18*16]) + bytes(raw[OFF_MEMIN + 30*16: OFF_MEMIN + 38*16])
            consts[key] += 1
print('ADC bit counts', dict(cnt), 'where', dict(pos_hist), 'distinct constant sets', len(consts), 'of', sum(consts.values()))
