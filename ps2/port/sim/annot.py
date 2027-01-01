"""annot.py <prof.bin> <symbols> <function (part of its name)> [thread, hex, last digits] [least cost shown, M cycles per vblank]:
the blocks of a function with their counts, their issue cost and the cost of their misses (see prof.py)."""
import bisect, os, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "../../../.venv/lib/python3.13/site-packages")); sys.path.insert(0, os.path.join(HERE, "../../vu"))
import capstone
from a9run import classify, COST
PRICE = [22, 11, 95, 45, 22, 25, 120, 6]; NAMES = "d dw L2 L2w i tlb u uw".split()
d = open(sys.argv[1], "rb").read(); syms = {}
for l in open(sys.argv[2], errors="replace"):
    p = l.rstrip("\n").split(" ", 2)
    if len(p) == 3 and p[0] and p[1] in "tTwW": syms[int(p[0], 16) & ~1] = p[2]
addrs = sorted(syms); want = sys.argv[3]; thread = sys.argv[4].upper() if len(sys.argv) > 4 else ""; least = float(sys.argv[5]) if len(sys.argv) > 5 else 0.01
md = {t: capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB if t else capstone.CS_MODE_ARM) for t in (0, 1)}
MISS = {(int(p[0], 16), int(p[1], 16)): [int(x) for x in p[2:]] for p in (l.split() for l in open(sys.argv[1][:-4] + ".miss"))}
vb, th = struct.unpack_from("<2I", d, 0); o = 8
for _ in range(th):
    tid, n = struct.unpack_from("<2I", d, o); o += 8; rows = []
    for _ in range(n):
        a, sz, cnt = struct.unpack_from("<3I", d, o); code = d[o + 12:o + 12 + (sz & ~1)]; o += 12 + (sz & ~1)
        if not ("%08X" % tid).endswith(thread) or a >= 0xE0000000: continue
        i = bisect.bisect_right(addrs, a) - 1
        if i < 0 or want not in syms[addrs[i]]: continue
        ins = list(md[sz & 1].disasm(code, a)); lo = sum(COST[classify(i)][0] for i in ins); hi = sum(COST[classify(i)][1] for i in ins)
        m = MISS.get((tid, a), [0] * 8); rows.append((a, cnt, (lo + min(hi, 3 * lo)) / 2 * cnt, sum(x * y for x, y in zip(m, PRICE)), m, ins))
    if not rows: continue
    print("== thread %08X: %.3f M issue, %.3f M misses per vblank" % (tid, sum(r[2] for r in rows) / vb / 1e6, sum(r[3] for r in rows) / vb / 1e6))
    for a, cnt, c, w, m, ins in sorted(rows):
        if (c + w) / vb / 1e6 < least: continue
        print("-- %08X x %.0f: issue %.3f misses %.3f  %s" % (a, cnt / vb, c / vb / 1e6, w / vb / 1e6, " ".join("%s %.1fk" % (k, v / vb / 1e3) for k, v in zip(NAMES, m) if v > vb * 100)))
        for i in ins: print("     %s %s" % (i.mnemonic, i.op_str))
