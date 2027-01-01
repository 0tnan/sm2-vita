"""Symbolic execution of one path through a VU1 microprogram, to read what it
computes before rewriting it by hand.

Each VF lane holds an expression tree. Q, P and flag reads use the timing the
translator (vu2c.py) resolved: the generated C names, for every reader, the
instruction whose result it sees. Branches follow the decisions given.

Usage: python3 -I vusym.py <micro.bin> <prog.c> <start_hex> <stop_hex> [pc=t|f|N ...] [viR=name ...]
  pc=N: the branch at pc is taken N times, then not. viR=name: VI register R
  holds a symbolic address (e.g. vi7=item for 0x0298).
Prints the stores (address, lane, expression) and the branch conditions.
"""
import re
import struct
import sys

sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
import vudis  # noqa: E402

L = "xyzw"


class E(tuple):
    """Expression node: (op, args...). Leaves: ('in', name), ('c', value)."""

    def __new__(cls, *a):
        return tuple.__new__(cls, a)


def c(v):
    return E("c", v)


ZERO, ONE = c(0.0), c(1.0)


def mk(op, *a):
    # light simplification so the output stays readable
    if op == "add":
        if a[0] == ZERO:
            return a[1]
        if a[1] == ZERO:
            return a[0]
    if op == "sub" and a[1] == ZERO:
        return a[0]
    if op == "sub" and a[0] == ZERO:
        return E("neg", a[1])
    if op == "mul":
        if a[0] == ONE:
            return a[1]
        if a[1] == ONE:
            return a[0]
    if op in ("max", "min") and a[0] == a[1]:
        return a[0]
    if op == "max" and a[0] == ZERO and a[1] == ZERO:
        return ZERO
    if op == "max" and {a[0], a[1]} == {ONE}:
        return ONE
    if op == "max" and set(a) == {ONE}:
        return ONE
    return E(op, *a)


def resolve(prog_c):
    """reader pc -> defining pc, for Q/P/MAC/CLIP instance variables."""
    src = open(prog_c).read().splitlines()
    defs, uses = {}, {}
    pc = None
    for line in src:
        m = re.search(r"VU_TRACE\(0x([0-9a-f]+)\)", line)
        if m:
            pc = int(m.group(1), 16)
            continue
        m = re.match(r"\s*((?:q|p|mac|clip)_\d+)\s*=", line)
        if m:
            defs.setdefault(m.group(1), pc)
            rhs = line.split("=", 1)[1]
        else:
            rhs = line
        for v in re.findall(r"\b((?:q|p|mac|clip)_\d+)\b", rhs):
            if m and v == m.group(1):
                continue
            uses.setdefault(pc, {})[v.split("_")[0]] = v
    out = {}
    for pc, d in uses.items():
        for kind, v in d.items():
            out[(pc, kind)] = defs.get(v)
    return out


class Sym:
    def __init__(self, code, timing):
        self.code = code
        self.timing = timing
        self.vf = [[E("in", "vf%02d.%s" % (r, L[i])) for i in range(4)] for r in range(32)]
        self.vf[0] = [ZERO, ZERO, ZERO, ONE]
        self.acc = [E("in", "acc." + L[i]) for i in range(4)]
        self.vi = [E("in", "vi%02d" % r) for r in range(16)]
        self.vi[0] = 0
        self.I = E("in", "I")
        self.res_q, self.res_p = {}, {}  # def pc -> expression
        self.res_mac, self.res_clip = {}, {}  # def pc -> per-lane values / clip list
        self.clips = []  # (pc, judged vector)
        self.mem = {}  # (base, off, lane) -> expr
        self.stores = []
        self.conds = []
        self.kicks = []

    # -- helpers
    def addr(self, base, off):
        b = self.vi[base]
        if isinstance(b, int):
            return ("abs", (b + off) & 0x3FF)
        if isinstance(b, tuple) and len(b) == 2 and b[0] == "rel":
            return (b[1][0], b[1][1] + off)
        return (str(b), off)

    def load(self, a, lane):
        k = (a[0], a[1], lane)
        if k in self.mem:
            return self.mem[k]
        if a[0] == "abs":
            return E("in", "m%d.%s" % (a[1], L[lane]))
        return E("in", "%s[%d].%s" % (a[0], a[1], L[lane]))

    def vi_val(self, r):
        return self.vi[r]

    def vi_add(self, r, k):
        v = self.vi[r]
        if isinstance(v, int):
            return (v + k) & 0xFFFF
        if isinstance(v, tuple) and len(v) == 2 and v[0] == "rel":
            return ("rel", (v[1][0], v[1][1] + k))
        return ("rel", (str(v), k))

    # -- upper
    def upper(self, u, pc, newI_pending):
        op = u["op"]
        if op == "NOP":
            return []
        dest = [i for i in range(4) if L[i] in u["dest"]]
        fs, ft, fd = self.vf[u["fs"]], self.vf[u["ft"]], self.vf[u["fd"]]
        base = op.replace("bc", "")
        if "bc" in op:
            t = [ft[u["bc"]]] * 4
        elif op.endswith("q"):
            d = self.timing.get((pc, "q"))
            t = [self.res_q.get(d, E("in", "Q@%s" % d))] * 4
            base = op[:-1]
        elif op.endswith("i"):
            t = [self.I] * 4
            base = op[:-1]
        else:
            t = ft
        writes = []
        if base in ("ITOF0", "ITOF4", "ITOF12", "ITOF15", "FTOI0", "FTOI4", "FTOI12", "FTOI15", "ABS"):
            for i in dest:
                writes.append(("vf", u["ft"], i, mk(base.lower(), fs[i])))
            return writes
        if base == "CLIP":
            self.clips.append((pc, (fs[0], fs[1], fs[2], ft[3])))
            return []
        if base == "OPMULA" or base == "OPMSUB":
            perm = {0: (1, 2), 1: (2, 0), 2: (0, 1)}
            for i in dest:
                a, b2 = perm[i]
                r = mk("mul", fs[a], ft[b2])
                if base == "OPMSUB":
                    r = mk("sub", self.acc[i], r)
                writes.append(("acc", 0, i, r) if base == "OPMULA" else ("vf", u["fd"], i, r))
            return writes
        acc_out = base.endswith("A") and base not in ("MADD",) or base in ("ADDA", "SUBA", "MULA", "MADDA", "MSUBA")
        b = base[:-1] if acc_out else base
        res = {}
        for i in dest:
            if b == "ADD":
                r = mk("add", fs[i], t[i])
            elif b == "SUB":
                r = mk("sub", fs[i], t[i])
            elif b == "MUL":
                r = mk("mul", fs[i], t[i])
            elif b == "MADD":
                r = mk("add", self.acc[i], mk("mul", fs[i], t[i]))
            elif b == "MSUB":
                r = mk("sub", self.acc[i], mk("mul", fs[i], t[i]))
            elif b == "MAX":
                r = mk("max", fs[i], t[i])
            elif b == "MINI":
                r = mk("min", fs[i], t[i])
            else:
                raise NotImplementedError(op)
            res[i] = r
        if b in ("ADD", "SUB", "MUL", "MADD", "MSUB"):
            self.res_mac[pc] = dict(res)
        for i, r in res.items():
            writes.append(("acc", 0, i, r) if acc_out else ("vf", fd and u["fd"], i, r))
        return writes

    # -- lower; returns (writes, branch)
    def lower(self, l, pc):
        op = l["op"]
        dest = [i for i in range(4) if L[i] in l["dest"]]
        w = []
        br = None
        if op in ("LQ", "LQI", "LQD"):
            if op == "LQD":
                self.vi[l["is_"]] = self.vi_add(l["is_"], -1)
            a = self.addr(l["is_"], l["imm11"] if op == "LQ" else 0)
            for i in dest:
                w.append(("vf", l["ft"], i, self.load(a, i)))
            if op == "LQI":
                w.append(("vi", l["is_"], 0, self.vi_add(l["is_"], 1)))
        elif op in ("SQ", "SQI", "SQD"):
            if op == "SQD":
                self.vi[l["it"]] = self.vi_add(l["it"], -1)
            a = self.addr(l["it"], l["imm11"] if op == "SQ" else 0)
            for i in dest:
                self.mem[(a[0], a[1], i)] = self.vf[l["fs"]][i]
                self.stores.append((pc, a, i, self.vf[l["fs"]][i]))
            if op == "SQI":
                w.append(("vi", l["it"], 0, self.vi_add(l["it"], 1)))
        elif op == "ISW":
            a = self.addr(l["is_"], l["imm11"])
            for i in dest:
                v = E("vi", self.vi[l["it"]]) if not isinstance(self.vi[l["it"]], int) else c(self.vi[l["it"]])
                self.mem[(a[0], a[1], i)] = v
                self.stores.append((pc, a, i, v))
        elif op == "ILW":
            a = self.addr(l["is_"], l["imm11"])
            i = dest[0]
            w.append(("vi", l["it"], 0, ("ld", a, i)))
        elif op == "IADDIU":
            w.append(("vi", l["it"], 0, self.vi_add(l["is_"], l["imm15"])))
        elif op == "ISUBIU":
            w.append(("vi", l["it"], 0, self.vi_add(l["is_"], -l["imm15"])))
        elif op == "IADDI":
            w.append(("vi", l["it"], 0, self.vi_add(l["is_"], l["imm5"])))
        elif op in ("IADD", "ISUB", "IOR", "IAND"):
            a, b = self.vi[l["is_"]], self.vi[l["it"]]
            if isinstance(a, int) and isinstance(b, int):
                v = {"IADD": a + b, "ISUB": a - b, "IOR": a | b, "IAND": a & b}[op] & 0xFFFF
            elif op == "IADD" and b == 0:
                v = a
            else:
                v = (op.lower(), a, b)
            w.append(("vi", l["id_"], 0, v))
        elif op == "MOVE":
            for i in dest:
                w.append(("vf", l["ft"], i, self.vf[l["fs"]][i]))
        elif op == "MR32":
            for i in dest:
                w.append(("vf", l["ft"], i, self.vf[l["fs"]][(i + 1) & 3]))
        elif op == "MTIR":
            w.append(("vi", l["it"], 0, ("rel", ("%s" % fmt(self.vf[l["fs"]][l["fsf"]], {}), 0))))
        elif op == "MFIR":
            for i in dest:
                w.append(("vf", l["ft"], i, E("mfir", str(self.vi[l["is_"]]))))
        elif op in ("DIV", "SQRT", "RSQRT"):
            ft = self.vf[l["ft"]][l["ftf"]]
            fs = self.vf[l["fs"]][l["fsf"]]
            if op == "DIV":
                v = ONE if False else mk("div", fs, ft)
            elif op == "SQRT":
                v = mk("sqrt", ft)
            else:
                v = mk("div", fs, mk("sqrt", ft))
            self.res_q[pc] = v
        elif op in ("ERCPR",):
            self.res_p[pc] = mk("div", ONE, self.vf[l["fs"]][l["fsf"]])
        elif op == "MFP":
            d = self.timing.get((pc, "p"))
            v = self.res_p.get(d, E("in", "P@%s" % d))
            for i in dest:
                w.append(("vf", l["ft"], i, v))
        elif op in ("WAITQ", "WAITP"):
            pass
        elif op == "FMAND":
            d = self.timing.get((pc, "mac"))
            w.append(("vi", l["it"], 0, ("fmand", d, self.res_mac.get(d), self.vi[l["is_"]])))
        elif op == "FCAND":
            d = self.timing.get((pc, "clip"))
            hist = [cl for cl in self.clips if cl[0] <= d][-4:] if d is not None else []
            w.append(("vi", 1, 0, ("fcand", l["imm24"], tuple(h[0] for h in hist))))
        elif op == "FSAND":
            d = self.timing.get((pc, "mac"))
            w.append(("vi", l["it"], 0, ("fsand", l["imm12"], d)))
        elif op == "FCSET":
            self.clips.append((pc, ("reset", l["imm24"])))
        elif op in ("FCOR", "FCEQ", "FCGET"):
            d = self.timing.get((pc, "clip"))
            hist = [cl for cl in self.clips if cl[0] <= d][-4:] if d is not None else []
            w.append(("vi", 1 if op != "FCGET" else l["it"], 0, (op.lower(), l.get("imm24"), tuple(h[0] for h in hist))))
        elif op == "ELENG":
            x = self.vf[l["fs"]]
            self.res_p[pc] = mk("sqrt", mk("add", mk("mul", x[0], x[0]), mk("add", mk("mul", x[1], x[1]), mk("mul", x[2], x[2]))))
        elif op == "XGKICK":
            self.kicks.append((pc, self.vi[l["is_"]]))
        elif op in vudis.BRANCHES:
            br = (op, l)
        else:
            raise NotImplementedError(op)
        return w, br

    def run(self, start, stop, decide):
        pc = start
        pending = None  # (target) after delay slot
        steps = 0
        while steps < 2000:
            steps += 1
            lo, up = struct.unpack_from("<II", self.code, pc)
            u = vudis.decode_upper(up)
            uw = self.upper(u, pc, None)
            lw, br = ([], None)
            if u["I"]:
                newI = c(struct.unpack("<f", struct.pack("<I", lo))[0])
            else:
                lw, br = self.lower(vudis.decode_lower(lo), pc)
                newI = None
            # commit: lower first, upper wins
            for kind, r, i, v in lw + uw:
                if kind == "vf":
                    if r != 0:
                        self.vf[r][i] = v
                elif kind == "acc":
                    self.acc[i] = v
                elif kind == "vi":
                    if r != 0:
                        self.vi[r] = v
            if newI is not None:
                self.I = newI
            nxt = pc + 8
            if pending is not None:
                nxt = pending
                pending = None
            if br:
                op, l = br
                tgt = pc + 8 + l["imm11"] * 8
                if op == "B":
                    pending = tgt
                else:
                    taken = decide.get(pc)
                    if isinstance(taken, int) and not isinstance(taken, bool):
                        decide[pc] = taken - 1
                        taken = taken > 0
                    self.conds.append((pc, op, l, taken))
                    if taken:
                        pending = tgt
            if pc == stop:
                break
            pc = nxt


def fmt(e, names):
    if isinstance(e, E):
        if e in names:
            return names[e]
        if e[0] == "in":
            return e[1]
        if e[0] == "c":
            v = e[1]
            return ("%g" % v) if isinstance(v, float) else str(v)
        if e[0] in ("add", "sub", "mul", "div"):
            sym = {"add": "+", "sub": "-", "mul": "*", "div": "/"}[e[0]]
            return "(%s %s %s)" % (fmt(e[1], names), sym, fmt(e[2], names))
        return "%s(%s)" % (e[0], ", ".join(fmt(a, names) for a in e[1:]))
    return str(e)


def main():
    micro, prog_c, start, stop = sys.argv[1:5]
    decide, bases = {}, {}
    for a in sys.argv[5:]:
        k, v = a.split("=")
        if k.startswith("vi"):  # viN=name: VI register N holds the address "name"
            bases[int(k[2:])] = v
            continue
        decide[int(k, 16)] = (v == "t") if v in ("t", "f") else int(v)
    s = Sym(open(micro, "rb").read(), resolve(prog_c))
    for r, name in bases.items():
        s.vi[r] = ("rel", (name, 0))
    s.run(int(start, 16), int(stop, 16), decide)
    # name shared subexpressions
    count = {}

    def walk(e):
        if isinstance(e, E) and e[0] not in ("in", "c"):
            count[e] = count.get(e, 0) + 1
            if count[e] == 1:
                for a in e[1:]:
                    walk(a)
    for st in s.stores:
        walk(st[3])
    names = {}
    order = []

    def name(e):
        if isinstance(e, E) and e[0] not in ("in", "c"):
            for a in e[1:]:
                name(a)
            if count.get(e, 0) > 1 and e not in names:
                names[e] = "t%d" % len(names)
                order.append(e)
    for st in s.stores:
        name(st[3])
    for e in order:
        n = names.pop(e)
        print("%s = %s" % (n, fmt(e, names)))
        names[e] = n
    for pc, a, i, v in s.stores:
        print("%04x  %s[%d].%s = %s" % (pc, a[0], a[1], L[i], fmt(v, names)))
    for pc, op, l, taken in s.conds:
        print("branch %04x %s taken=%s" % (pc, op, taken))
    print("vi:", {r: s.vi[r] for r in range(1, 16)})


if __name__ == "__main__":
    main()
