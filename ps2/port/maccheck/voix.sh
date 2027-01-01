#!/bin/zsh
# ./voix.sh <out.iso> : the European disc with the American sounds in the place of its own, for the Mac (the port does it while it reads, src/languages.cpp)
set -e; O=${1:a}; cd "$(dirname "$0")"; I=(../../../iso/*Europe*.iso(N) ../../../iso/*USA*.iso(N)); [ $#I = 2 ] || { echo "two discs are needed in iso/"; exit 1 }
cp -c $I[1] $O 2>/dev/null || cp $I[1] $O; chmod u+w $O
python3 -I - $I[2] $O <<'P'
import mmap, struct, sys
def pak(m):
    at, n = struct.unpack_from("<I", m, 32926)[0] * 2048, struct.unpack_from("<I", m, 32934)[0]; i = m.find(b"SOUNDS.PAK;1", at, at + n) - 33
    return struct.unpack_from("<I", m, i + 2)[0] * 2048, struct.unpack_from("<I", m, i + 10)[0]
g = open(sys.argv[1], "rb"); u = mmap.mmap(g.fileno(), 0, access=mmap.ACCESS_READ); f = open(sys.argv[2], "r+b"); a, n = pak(u); b, k = pak(mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)); assert n <= k
f.seek(b)
for i in range(0, n, 1 << 24): f.write(u[a + i:a + min(n, i + (1 << 24))])
P
