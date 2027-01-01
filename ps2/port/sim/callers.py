"""Who calls a function, on the emulator thread: python -I callers.py <prof.bin> <sym.txt> <function>... : calls per vblank"""
import sys, struct, bisect, os
from collections import Counter
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.venv/lib/python3.13/site-packages"))
import capstone
syms = {}
for l in open(sys.argv[2], errors="replace"):
    p = l.rstrip("\n").split(" ", 2)
    if len(p) == 3 and p[0] and p[1] in "tTwW": syms[int(p[0], 16) & ~1] = p[2]
addrs = sorted(syms)
name = lambda a: syms[addrs[bisect.bisect_right(addrs, a) - 1]]
want = sys.argv[3:]
md = {t: capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB if t else capstone.CS_MODE_ARM) for t in (0, 1)}
d = open(sys.argv[1], "rb").read()
vb, threads = struct.unpack_from("<2I", d, 0); o = 8; c = {w: Counter() for w in want}
for _ in range(threads):
    tid, n = struct.unpack_from("<2I", d, o); o += 8
    for _ in range(n):
        a, sz, cnt = struct.unpack_from("<3I", d, o); code = d[o + 12:o + 12 + (sz & ~1)]; o += 12 + (sz & ~1)
        if tid != 0x4001004F: continue
        last = None
        for last in md[sz & 1].disasm(code, a): pass
        if last is None or last.mnemonic.split(".")[0] not in ("bl", "blx", "b") or not last.op_str.startswith("#"): continue
        t = int(last.op_str[1:], 16)
        i = bisect.bisect_left(addrs, t & ~1)
        if i < len(addrs) and addrs[i] == t & ~1 and syms[addrs[i]] in c: c[syms[addrs[i]]][name(a)] += cnt
for w in want:
    print("== %s: %.0f per vblank" % (w, sum(c[w].values()) / vb))
    for k, v in c[w].most_common(14): print("   %8.1f  %s" % (v / vb, k[:130]))
