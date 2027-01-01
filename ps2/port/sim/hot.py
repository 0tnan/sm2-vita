"""The hot blocks of one function: python -I hot.py <prof.bin> <sym.txt> <function> [blocks] : ARM code, times executed, cost"""
import sys, struct, bisect, os
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "../../../.venv/lib/python3.13/site-packages")); sys.path.insert(0, os.path.join(HERE, "../../vu"))
import capstone
from a9run import classify, COST
d = open(sys.argv[1], "rb").read(); show = int(sys.argv[4]) if len(sys.argv) > 4 else 6
syms = {}
for l in open(sys.argv[2], errors="replace"):
    p = l.rstrip("\n").split(" ", 2)
    if len(p) == 3 and p[0] and p[1] in "tTwW": syms[int(p[0], 16) & ~1] = p[2]
addrs = sorted(syms); md = {t: capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB if t else capstone.CS_MODE_ARM) for t in (0, 1)}
vb, threads = struct.unpack_from("<2I", d, 0); o = 8; blocks = {}
for _ in range(threads):
    tid, n = struct.unpack_from("<2I", d, o); o += 8
    for _ in range(n):
        a, sz, cnt = struct.unpack_from("<3I", d, o); code = d[o + 12:o + 12 + (sz & ~1)]; o += 12 + (sz & ~1)
        i = bisect.bisect_right(addrs, a) - 1
        if i < 0 or sys.argv[3] not in syms[addrs[i]]: continue
        ins = list(md[sz & 1].disasm(code, a)); lo = sum(COST[classify(x)][0] for x in ins); hi = sum(COST[classify(x)][1] for x in ins)
        b = blocks.setdefault(a, [0, ins, (lo + min(hi, 3 * lo)) / 2]); b[0] += cnt
tot = sum(b[0] * b[2] for b in blocks.values()); print("%d blocks, %.3f M cycles per vblank, %.3f M instructions" % (len(blocks), tot / vb / 1e6, sum(b[0] * len(b[1]) for b in blocks.values()) / vb / 1e6))
for a, b in sorted(blocks.items(), key=lambda x: -x[1][0] * x[1][2])[:show]:
    print("\n%08X: %.1f %%, %d times per vblank, %d instructions, %.0f cycles" % (a, 100 * b[0] * b[2] / tot, b[0] / vb, len(b[1]), b[2]))
    if len(sys.argv) > 5:
        for x in b[1]: print("   %-10s %s" % (x.mnemonic, x.op_str))
