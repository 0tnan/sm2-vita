#!/bin/zsh
# ./cache.sh : ../jit.bin for the current ../sm2vita.elf: the executable itself
# compiles ../blocs/blocs.bin, in slices, in parallel simulators
cd "$(dirname "$0")"; N=${1:-6}
python3 -I - $N <<'PY'
import os, struct, sys
n = int(sys.argv[1]); d = open('../blocs/blocs.bin', 'rb').read(); r = []; i = 0
while i < len(d):
    c = struct.unpack_from('<4I', d, i)[3]; r.append(d[i:i + 16 + c * 4]); i += 16 + c * 4
r.sort(key=len)
for k in range(n):
    p = 'cache%d/root/ux0/data/sm2vita' % k; os.makedirs(p, exist_ok=True)
    open(p + '/blocs.bin', 'wb').write(b''.join(r[k::n]))
    if os.path.exists(p + '/jit.bin'): os.truncate(p + '/jit.bin', 0)
PY
rm -f ../jit.bin # else the blocks are found in it and none is written
R=$(cd ../../.. && pwd); [ sym.txt -nt ../sm2vita.elf ] || $R/tools/vitasdk/bin/arm-vita-eabi-nm -C ../sm2vita.elf > sym.txt
echo wait:1000000 > cache.txt
# it stops by itself once all is compiled: 3600 s is for a slow computer
for k in {0..$((N - 1))}; do ./run.sh cache.txt cache$k 3600 > /dev/null & done; wait
python3 -I - $N <<'PY'
import struct, sys
out, n, head = b'', 0, None
for k in range(int(sys.argv[1])):
    d = open('cache%d/root/ux0/data/sm2vita/jit.bin' % k, 'rb').read()
    assert head is None or d[:48] == head, 'different builds'
    head = d[:48]; out += d[48:]
    log = open('cache%d/log.txt' % k).read(); assert 'finished:' in log, 'slice %d did not finish' % k
    n += int(log.split('finished: ')[1].split()[0]); print(log.split('[CACHE] finished: ')[1].split('\n')[0])
import re
here, funcs = None, set()
for l in open('sym.txt'):
    v, kind, name = l.rstrip('\n').split(' ', 2) if l[0] != ' ' else (None, 0, 0)
    if v and kind in 'tTwW': funcs.add(int(v, 16) & ~1)
    if v and name.startswith('HostBlockFind('): here = int(v, 16) | 1
i = refs = 0
while i < len(out):
    e = struct.unpack_from('<11I', out, i); code = i + 44; at = code + (e[9] + 3 & ~3); assert e[0] == 0x4B4C4253
    for r in struct.unpack_from('<%dI' % e[10], out, at):
        o = code + (r & 0x7FFFFFFF); a, b = struct.unpack_from('<2I', out, o) if r >> 31 else (struct.unpack_from('<I', out, o)[0], 0)
        if r >> 31: a = (a >> 4 & 0xF000 | a & 0xFFF) | (b >> 4 & 0xF000 | b & 0xFFF) << 16
        assert a + here & 0xFFFFFFFE in funcs, 'address %08X is not a function' % (a + here & 0xFFFFFFFF)
        refs += 1
    i = at + e[10] * 4
print('%d addresses of functions, all known' % refs)
open('../jit.bin', 'wb').write(head + out); print('jit.bin: %d blocks, %d KB' % (n, len(out) // 1024))
PY
