"""Register liveness for VU1 microcode (field granularity for VF and ACC).

Usage: python3 -I vulive.py <micro.bin> <start_hex> <end_hex> <pc_hex>...
Prints the registers live on entry to each given pc: what code reached from
there may read before writing. Program end ([E]) reads what the next
run of the same program reads (fixpoint from <start>), or everything with
VU_LIVE_EXIT=all. JR vi_k goes to the
return sites of every BAL that links vi_k.
"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vudis

F = "xyzw"
ALL = frozenset(["vf%d.%s" % (r, c) for r in range(1, 32) for c in F] + ["acc.%s" % c for c in F] +
                ["vi%d" % r for r in range(1, 16)] + ["Q", "P", "I", "MAC", "STATUS", "CLIP"])

def vf(r, fields):
    return set() if r == 0 else {"vf%d.%s" % (r, c) for c in fields}

def vi(r):
    return set() if r == 0 else {"vi%d" % r}

def upper_rw(u):
    op, d = u["op"], u["dest"]
    R, W = set(), set()
    if op == "NOP":
        return R, W
    base = op.replace("bc", "")
    bc = F[u["bc"]] if "bc" in op else None
    if op == "CLIP":
        return vf(u["fs"], "xyz") | vf(u["ft"], "w") | {"CLIP"}, {"CLIP"}
    if base in ("ABS",) or base.startswith(("FTOI", "ITOF")):
        return vf(u["fs"], d), vf(u["ft"], d)
    if base == "OPMULA":
        return vf(u["fs"], "xyz") | vf(u["ft"], "xyz"), {"acc.x", "acc.y", "acc.z", "MAC", "STATUS"}
    if base == "OPMSUB":
        return vf(u["fs"], "xyz") | vf(u["ft"], "xyz") | {"acc.x", "acc.y", "acc.z"}, vf(u["fd"], "xyz") | {"MAC", "STATUS"}
    to_acc = base.endswith(("A", "Aq", "Ai")) and base not in ("MADD", "MAX")
    to_acc = base in ("ADDA", "SUBA", "MULA", "MADDA", "MSUBA", "ADDAq", "SUBAq", "MULAq", "MADDAq", "MSUBAq",
                      "ADDAi", "SUBAi", "MULAi", "MADDAi", "MSUBAi")
    R |= vf(u["fs"], d)
    if bc:
        R |= vf(u["ft"], bc)
    elif base.endswith("q"):
        R.add("Q")
    elif base.endswith("i"):
        R.add("I")
    else:
        R |= vf(u["ft"], d)
    if base.startswith(("MADD", "MSUB")):
        R |= {"acc.%s" % c for c in d}
    if to_acc:
        W |= {"acc.%s" % c for c in d}
    else:
        W |= vf(u["fd"], d)
    if not base.startswith(("MAX", "MINI")):
        W |= {"MAC", "STATUS"}
    return R, W

def lower_rw(l):
    op, d = l["op"], l["dest"]
    fsf, ftf = F[l.get("fsf", 0)], F[l.get("ftf", 0)]
    it, is_, id_ = l["it"], l["is_"], l["id_"]
    if op == "LQ": return vi(is_), vf(l["ft"], d)
    if op == "SQ": return vf(l["fs"], d) | vi(it), set()
    if op in ("LQI", "LQD"): return vi(is_), vf(l["ft"], d) | vi(is_)
    if op in ("SQI", "SQD"): return vf(l["fs"], d) | vi(it), vi(it)
    if op in ("ILW", "ILWR"): return vi(is_), vi(it)
    if op in ("ISW", "ISWR"): return vi(is_) | vi(it), set()
    if op in ("IADD", "ISUB", "IAND", "IOR"): return vi(is_) | vi(it), vi(id_)
    if op in ("IADDI", "IADDIU", "ISUBIU"): return vi(is_), vi(it)
    if op == "MOVE": return vf(l["fs"], d), vf(l["ft"], d)
    if op == "MR32":
        rot = {"x": "y", "y": "z", "z": "w", "w": "x"}
        return vf(l["fs"], "".join(rot[c] for c in d)), vf(l["ft"], d)
    if op == "MFIR": return vi(is_), vf(l["ft"], d)
    if op == "MTIR": return vf(l["fs"], fsf), vi(it)
    if op == "DIV": return vf(l["fs"], fsf) | vf(l["ft"], ftf), {"Q", "STATUS"}
    if op == "SQRT": return vf(l["ft"], ftf), {"Q", "STATUS"}
    if op == "RSQRT": return vf(l["fs"], fsf) | vf(l["ft"], ftf), {"Q", "STATUS"}
    if op in ("WAITQ", "WAITP", "B"): return set(), set()
    if op in ("ERCPR", "ESQRT", "ERSQRT", "ESIN", "EATAN", "EEXP"): return vf(l["fs"], fsf), {"P"}
    if op in ("ESADD", "ERSADD", "ELENG", "ERLENG"): return vf(l["fs"], "xyz"), {"P"}
    if op in ("ESUM",): return vf(l["fs"], "xyzw"), {"P"}
    if op in ("EATANxy", "EATANxz"): return vf(l["fs"], "xyz"), {"P"}
    if op == "MFP": return {"P"}, vf(l["ft"], d)
    if op in ("FSAND", "FSOR", "FSEQ"): return {"STATUS"}, vi(it)
    if op == "FSSET": return {"STATUS"}, {"STATUS"}
    if op in ("FMAND", "FMOR", "FMEQ"): return {"MAC"} | vi(is_), vi(it)
    if op in ("FCAND", "FCOR", "FCEQ"): return {"CLIP"}, vi(1)
    if op == "FCSET": return set(), {"CLIP"}
    if op == "FCGET": return {"CLIP"}, vi(it)
    if op == "BAL": return set(), vi(it)
    if op == "JR": return vi(is_), set()
    if op == "JALR": return vi(is_), vi(it)
    if op in ("IBEQ", "IBNE"): return vi(is_) | vi(it), set()
    if op in ("IBLTZ", "IBGTZ", "IBLEZ", "IBGEZ"): return vi(is_), set()
    if op == "XGKICK": return vi(is_), set()
    if op in ("XTOP", "XITOP"): return set(), vi(it)
    if op in ("RNEXT", "RGET"): return set(), vf(l["ft"], d)
    if op in ("RINIT", "RXOR"): return vf(l["fs"], fsf), set()
    raise NotImplementedError(op)

def analyse(code, start, end, at_exit=ALL):
    pairs = {}
    for pc in range(start, end, 8):
        lo, up = struct.unpack_from("<II", code, pc)
        u = vudis.decode_upper(up)
        R, W = upper_rw(u)
        if u["I"]:
            lr, lw, l = set(), {"I"}, None
        else:
            l = vudis.decode_lower(lo)
            lr, lw = lower_rw(l)
        # both halves read before either writes; upper wins on a common target
        pairs[pc] = (u, l, R | lr, W | lw)
    links = {}
    for pc, (u, l, _, _) in pairs.items():
        if l and l["op"] in ("BAL", "JALR"):
            links.setdefault(l["it"], set()).add(pc + 16)
    succ = {}
    for pc, (u, l, _, _) in pairs.items():
        s = set()
        prev = pairs.get(pc - 8)
        pl = prev[1] if prev else None
        if prev and prev[0]["E"]:
            s = {"EXIT"}  # this pair is the [E] delay slot
        elif pl and pl["op"] in vudis.BRANCHES:  # this pair is a branch delay slot
            op = pl["op"]
            tgt = pc + pl["imm11"] * 8
            if op in ("B", "BAL"):
                s = {tgt}
            elif op in ("JR", "JALR"):
                s = set(links.get(pl["is_"], set())) or {"EXIT"}
            else:
                s = {tgt, pc + 8}
        else:
            s = {pc + 8}
        succ[pc] = {x for x in s if x == "EXIT" or x in pairs}
    live = {pc: set() for pc in pairs}
    changed = True
    while changed:
        changed = False
        for pc in sorted(pairs, reverse=True):
            out = set()
            for s in succ[pc]:
                out |= at_exit if s == "EXIT" else live[s]
            _, _, R, W = pairs[pc]
            new = (out - W) | R
            if new != live[pc]:
                live[pc] = new
                changed = True
    return pairs, succ, live

def fmt(regs):
    vfs = {}
    other = []
    for r in sorted(regs):
        if r.startswith(("vf", "acc")):
            n, c = r.split(".")
            vfs.setdefault(n, "")
            vfs[n] += c
        else:
            other.append(r)
    key = lambda n: (n.startswith("acc"), int(n[2:]) if n.startswith("vf") else 0)
    return " ".join("%s.%s" % (n, "".join(c for c in F if c in vfs[n])) for n in sorted(vfs, key=key)) + \
        "  " + " ".join(sorted(other, key=lambda r: (not r.startswith("vi"), int(r[2:]) if r.startswith("vi") else 0, r)))

if __name__ == "__main__":
    code = open(sys.argv[1], "rb").read()
    start, end = int(sys.argv[2], 16), int(sys.argv[3], 16)
    # at program end: what the next run of this program reads (fixpoint from
    # its first entry); VU_LIVE_EXIT=all for "the next program may read anything"
    if os.environ.get("VU_LIVE_EXIT") == "all":
        pairs, succ, live = analyse(code, start, end)
    else:
        # VI registers too: check.c compares them at the end of the run
        at_exit = frozenset("vi%d" % r for r in range(1, 16))
        while True:
            pairs, succ, live = analyse(code, start, end, at_exit)
            nxt = frozenset(live[start]) | at_exit
            if nxt == at_exit:
                break
            at_exit = nxt
        print("live at program end (read by the next run from %04x): %s" % (start, fmt(at_exit)))
    for a in sys.argv[4:]:
        pc = int(a, 16)
        print("%04x: %s" % (pc, fmt(live[pc])))
