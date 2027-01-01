"""What the instructions of the automatic VU1 programs are: python -I mix.py <prof.bin> <sym.txt> [name part]"""
import sys, struct, bisect, os, collections
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "../../../.venv/lib/python3.13/site-packages")); sys.path.insert(0, os.path.join(HERE, "../../vu"))
import capstone
from a9run import classify, COST
d = open(sys.argv[1], "rb").read(); part = sys.argv[3] if len(sys.argv) > 3 else "vu_auto"
syms = {}
for l in open(sys.argv[2], errors="replace"):
    p = l.rstrip("\n").split(" ", 2)
    if len(p) == 3 and p[0] and p[1] in "tTwW": syms[int(p[0], 16) & ~1] = p[2]
addrs = sorted(syms); md = {t: capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB if t else capstone.CS_MODE_ARM) for t in (0, 1)}
def kind(x):
    m, o = x.mnemonic, x.op_str
    if m.startswith(("vldr", "vstr", "vldm", "vstm", "vpush", "vpop")) or (m.startswith(("vld1", "vst1")) and "[sp" in o): return "stack/const " + ("load" if m.startswith(("vldr", "vld", "vpop")) else "store")
    if m.startswith("vmov") and o.split(",")[0].strip().startswith("r"): return "NEON->core"
    if m.startswith("vmov") and "r" in o.split(",")[-1] and not o.split(",")[-1].strip().startswith(("d", "q", "s", "#")): return "core->NEON"
    if m.startswith(("vorr", "vmov", "vswp")): return "copy"
    if m.startswith(("vmin.s32", "vmin.u32")): return "clamp or min"
    if m.startswith(("vext", "vdup", "vtrn", "vuzp", "vzip", "vrev", "vsli", "vsri", "vshl.i64", "vshr.u64")): return "shuffle"
    if m.startswith(("vbit", "vbif", "vbsl")): return "select"
    if m.startswith(("vdiv", "vsqrt")): return "div/sqrt"
    if m.startswith(("vmla", "vmls", "vmul", "vadd", "vsub")): return "float"
    if m.startswith(("vld", "vst")): return "vector memory"
    if m.startswith("v"): return "other NEON"
    if m.startswith("b") and not m.startswith(("bic", "bfi", "bfc")): return "branch"
    if m.startswith(("ldr", "str", "ldm", "stm", "push", "pop")): return "core memory"
    return "core"
vb, threads = struct.unpack_from("<2I", d, 0); o = 8; n_, c_ = collections.Counter(), collections.Counter()
for _ in range(threads):
    tid, n = struct.unpack_from("<2I", d, o); o += 8
    for _ in range(n):
        a, sz, cnt = struct.unpack_from("<3I", d, o); code = d[o + 12:o + 12 + (sz & ~1)]; o += 12 + (sz & ~1)
        i = bisect.bisect_right(addrs, a) - 1
        if i < 0 or part not in syms[addrs[i]]: continue
        for x in md[sz & 1].disasm(code, a):
            c = COST[classify(x)]; k = kind(x); n_[k] += cnt; c_[k] += (c[0] + min(c[1], 3 * c[0])) / 2 * cnt
T, C = sum(n_.values()), sum(c_.values())
print("%s: %.2f M instructions, %.2f M cycles per vblank" % (part, T / vb / 1e6, C / vb / 1e6))
for k, v in c_.most_common(): print("   %-18s %5.1f %% of instructions, %5.1f %% of cycles" % (k, 100 * n_[k] / T, 100 * v / C))
