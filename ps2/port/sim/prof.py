"""Where the ARM instructions go: prof<i>.bin of the bench (SM2_PROF) summed by
thread, by group and by function, with the Cortex-A9 cost model of ../../vu.

Usage: python -I prof.py <prof.bin> <symbols (nm -C)> [functions shown]
Cycles are the issue costs only (no cache or TLB misses): a lower bound.
"""
import bisect
import os
import re
import struct
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "../../../.venv/lib/python3.13/site-packages"))
sys.path.insert(0, os.path.join(HERE, "../../vu"))
import capstone  # noqa: E402
from a9run import classify, COST  # noqa: E402

d = open(sys.argv[1], "rb").read()
show = int(sys.argv[3]) if len(sys.argv) > 3 else 25
syms = {}
for line in open(sys.argv[2], errors="replace"):
    p = line.rstrip("\n").split(" ", 2)
    if len(p) == 3 and p[0] and p[1] in "tTwW":
        syms[int(p[0], 16) & ~1] = p[2]
addrs = sorted(syms)
md = {t: capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB if t else capstone.CS_MODE_ARM) for t in (0, 1)}


KIND = {0x65650000: "EE ", 0x696F7000: "IOP", 0x76750000: "VU "}
jit = []
if os.path.exists(sys.argv[1][:-4] + ".jit"):
    jit = [tuple(int(x, 16) for x in l.split()) for l in open(sys.argv[1][:-4] + ".jit")]
    ctx = sorted({j[0] for j in jit if j[3] == 0x76750000})  # the VUs' contexts
    jit = sorted(j[1:3] + (("VU%s" % chr(97 + ctx.index(j[0]))) if j[0] in ctx else KIND.get(j[3], "?"),) + j[4:] for j in jit)


def jitname(a):
    i = bisect.bisect_right(jit, (a, 1 << 40)) - 1
    if i >= 0 and jit[i][0] <= a < jit[i][0] + jit[i][1]:
        return "JIT %s %08X-%08X" % (jit[i][2], jit[i][3], jit[i][4])
    return "generated code"


def group(name, a):
    if a >= 0xE0000000:
        return name[:7]
    if re.match(r"f_[0-9A-F]{8}", name) or name.startswith("ee_"):
        return "EE translated"
    if name.startswith("vu_") or "clip0f58" in name or "c10f8" in name or "c0f58" in name:
        return "VU1 native"
    for key, g in (("Spu", "SPU"), ("IPU", "IPU"), ("MPEG", "IPU"), ("Idct", "IPU"), ("IDCT", "IPU"), ("GSH_Gxm", "GS (Gxm)"), ("CGSHandler", "GS"), ("Gs", "GS"),
                   ("Vif", "VIF"), ("CVpu", "VU"), ("CDMAC", "DMAC"), ("Dmac", "DMAC"), ("Iop", "IOP"), ("CIopBios", "IOP"), ("CTimer", "timers"), ("CPS2OS", "EE BIOS"), ("CMemoryMap", "memory map"),
                   ("MemoryUtils", "memory map"), ("CPS2VM", "main loop"), ("Mips", "executor"), ("CEeExecutor", "executor"), ("SubSystem", "subsystem"), ("mem", "memcpy/memset")):
        if key in name:
            return g
    return "other"


# misses of the cache model (SM2_CACHE=1), by thread and block: L1 data read, write; L2 read, write; L1 code; TLB; uncached read, write
MISS = {}
if os.path.exists(sys.argv[1][:-4] + ".miss"):
    for l in open(sys.argv[1][:-4] + ".miss"):
        p = l.split()
        MISS[int(p[0], 16), int(p[1], 16)] = [int(x) for x in p[2:]]
# cycles for each, on top of the issue costs
PRICE = [float(x) for x in os.environ.get("PRICE", "22 11 95 45 22 25 120 6").split()]
vblanks, threads = struct.unpack_from("<2I", d, 0)
o = 8
print("%d vblanks" % vblanks)
for _ in range(threads):
    tid, n = struct.unpack_from("<2I", d, o)
    o += 8
    cyc, ins, cyg, f_ins, slow = Counter(), 0, Counter(), Counter(), Counter()
    issue, total = 0, [0] * 8
    for _ in range(n):
        a, sz, cnt = struct.unpack_from("<3I", d, o)
        code = d[o + 12:o + 12 + (sz & ~1)]
        o += 12 + (sz & ~1)
        lo = hi = k = 0
        for i in md[sz & 1].disasm(code, a):
            c = COST[classify(i)]
            lo, hi, k = lo + c[0], hi + c[1], k + 1
        i = bisect.bisect_right(addrs, a) - 1
        name = jitname(a) if a >= 0xE0000000 else syms[addrs[i]] if i >= 0 else "?"
        g = group(name, a)
        c = (lo + min(hi, 3 * lo)) / 2 * cnt
        issue += c
        if (tid, a) in MISS:
            m = MISS[tid, a]
            total = [x + y for x, y in zip(total, m)]
            w = sum(x * y for x, y in zip(m, PRICE))
            c += w
            slow[name] += w
        cyc[name] += c
        cyg[g] += c
        f_ins[name] += k * cnt
        ins += k * cnt
    tot = sum(cyc.values())
    if tot < 1e4 * vblanks:
        continue
    print("\nthread %08X: %.2f M instructions, ~%.2f M cycles per vblank = %.0f ms at 444 MHz" % (tid, ins / vblanks / 1e6, tot / vblanks / 1e6, tot / vblanks / 444e3))
    if MISS:
        print("   issue only: %.2f M; misses per vblank (thousands): L1D %.0f + %.0f w, L2 %.0f + %.0f w, L1I %.0f, TLB %.0f, uncached %.0f + %.0f w" % ((issue / vblanks / 1e6,) + tuple(x / vblanks / 1e3 for x in total)))
    for g, c in cyg.most_common(14):
        print("   %5.1f %%  %7.3f M  %s" % (100 * c / tot, c / vblanks / 1e6, g))
    print("   functions:")
    for f, c in cyc.most_common(show):
        print("   %5.1f %%  %7.3f M  %s%s" % (100 * c / tot, c / vblanks / 1e6, "(memory %4.2f)  " % (slow[f] / vblanks / 1e6) if MISS else "", f[:150]))
