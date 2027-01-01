"""What a VU1 program computes for a vertex, read from a run captured in the game: the path is the one of the run, every
number keeps where it comes from (vusym.py), and the packets it kicks are taken apart.

    python3 -I vuexpr.py <micro.bin> <prog.c> <caps> [run [vertex]]

Prints, for each packet: tag, registers, and for one vertex the expression of each field. Input cells are named after
their distance to the packet (b+N) or to the first other area that the vertex reads (p+N); mN is a fixed place."""
import os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.setrecursionlimit(20000)
import vudis
import vusym
from vusym import E, L, Sym, c, resolve, fmt

SIZE = 50720


def flt(u):
    e = u >> 23 & 255
    if e == 0: return 0.0
    if e == 255: return struct.unpack("<f", struct.pack("<I", u & 0x80000000 | 0x7F7FFFFF))[0]
    return struct.unpack("<f", struct.pack("<I", u))[0]


def bits(f):
    try: return struct.unpack("<I", struct.pack("<f", f))[0]
    except OverflowError: return 0xFF7FFFFF if f < 0 else 0x7F7FFFFF


class Cap:
    def __init__(self, d):
        h = struct.unpack_from("<4I60I", d, 0)
        self.addr, self.nkick = h[0], h[1]
        self.kicks = h[4:4 + min(60, h[1])]
        r = struct.unpack_from("<164I", d, 256)
        self.vf = [r[i * 4:i * 4 + 4] for i in range(32)]
        self.acc = r[128:132]; self.vi = r[132:148]
        self.q, self.i, self.p, self.r, self.clip, self.mac, self.status, self.top, self.itop = r[148:157]
        m = 256 + 1312 + 16384
        self.mem = struct.unpack_from("<4096I", d, m); self.out = struct.unpack_from("<4096I", d, m + 16384)


class Run(Sym):
    def __init__(self, code, timing, cap):
        super().__init__(code, timing)
        self.cap = cap
        self.vi = [v & 0xFFFF for v in cap.vi]; self.vi[0] = 0
        self.val = {}
        self.packets = []

    # numbers, as raw bits
    def bits(self, e):
        k = id(e)
        if k in self.val: return self.val[k][0]
        v = self._bits(e); self.val[k] = (v, e)
        return v

    def _bits(self, e):
        op = e[0]
        if op == "in":
            n = e[1]
            if n[0] == "v": return self.cap.vf[int(n[2:4])][L.index(n[5])]
            if n[0] == "m":
                a, l = n[1:].split("."); return self.cap.mem[int(a) * 4 + L.index(l)]
            if n == "I": return self.cap.i
            if n.startswith("acc"): return self.cap.acc[L.index(n[4])]
            if n[0] == "Q": return self.cap.q
            if n[0] == "P": return self.cap.p
            raise KeyError(n)
        if op == "raw": return e[1]
        if op == "c": return bits(e[1]) if isinstance(e[1], float) else e[1] & 0xFFFFFFFF
        if op == "mfir":
            v = int(e[1]); return (v & 0xFFFF) | (0xFFFF0000 if v & 0x8000 else 0)
        a = [self.bits(x) for x in e[1:]]
        if op in ("max", "min"):
            k = lambda u: -(u & 0x7FFFFFFF) - 1 if u >> 31 else u
            return (max if op == "max" else min)(a, key=k)
        if op.startswith("itof"):
            s = a[0] - (1 << 32) if a[0] >> 31 else a[0]; return bits(s / float(1 << int(op[4:])))
        f = [flt(x) for x in a]
        if op.startswith("ftoi"):
            v = int(f[0] * (1 << int(op[4:]))); return max(-1 << 31, min((1 << 31) - 1, v)) & 0xFFFFFFFF
        if op == "div":
            if f[1] == 0: return 0x7F7FFFFF | ((a[0] ^ a[1]) & 0x80000000)
            return bits(f[0] / f[1])
        return bits({"add": lambda: f[0] + f[1], "sub": lambda: f[0] - f[1], "mul": lambda: f[0] * f[1], "neg": lambda: -f[0], "sqrt": lambda: abs(f[0]) ** .5, "abs": lambda: abs(f[0])}[op]())

    def word(self, a, lane):
        k = ("abs", a & 0x3FF, lane)
        return self.bits(self.mem[k]) if k in self.mem else self.cap.mem[(a & 0x3FF) * 4 + lane]

    def vi_add(self, r, k): return (self.vi[r] + k) & 0xFFFF

    def lower(self, l, pc):
        op = l["op"]; dest = [i for i in range(4) if L[i] in l["dest"]]
        if op == "ILW": return [("vi", l["it"], 0, self.word(self.vi[l["is_"]] + l["imm11"], dest[0]) & 0xFFFF)], None
        if op == "ILWR": return [("vi", l["it"], 0, self.word(self.vi[l["is_"]], dest[0]) & 0xFFFF)], None
        if op == "ISWR": l = dict(l, op="ISW", imm11=0)
        if op == "MTIR": return [("vi", l["it"], 0, self.bits(self.vf[l["fs"]][l["fsf"]]) & 0xFFFF)], None
        if op == "XTOP": return [("vi", l["it"], 0, self.cap.top)], None
        if op == "XITOP": return [("vi", l["it"], 0, self.cap.itop)], None
        if op in ("FSSET", "WAITQ", "WAITP"): return [], None
        if op in ("BAL", "JALR"):
            w = [("vi", l["it"], 0, (pc + 16) // 8)]
            return w, (op, l)
        w, br = super().lower(l, pc)
        for i, x in enumerate(w):
            if x[0] == "vi" and isinstance(x[3], tuple):
                v = x[3]
                if v[0] == "fmand":
                    m = 0
                    for lane, e in (v[2] or {}).items():
                        b = self.bits(e)
                        if flt(b) == 0: m |= 8 >> lane
                        if b >> 31: m |= 0x80 >> lane
                    v = m & v[3]
                elif v[0] == "fcand":
                    f = 0; have = {cl[0]: cl[1] for cl in self.clips}
                    for p in v[2]:
                        t = have[p]
                        if t[0] == "reset": f = t[1]; continue
                        x3 = [flt(self.bits(k)) for k in t]; wv = abs(x3[3]); j = 0
                        for n in range(3): j |= (x3[n] > wv) << (2 * n) | (x3[n] < -wv) << (2 * n + 1)
                        f = (f << 6 | j) & 0xFFFFFF
                    v = int((f & v[1]) != 0)
                else: raise NotImplementedError(v[0])
                w[i] = (x[0], x[1], x[2], v)
        return w, br

    def go(self, start, kicks=1, steps=60000):
        pc = start; pending = None; end = False
        from vusym import vudis as V
        for _ in range(steps):
            lo, up = struct.unpack_from("<II", self.code, pc & 0x3FFF)
            u = V.decode_upper(up); uw = self.upper(u, pc, None); lw, br, newI = [], None, None
            if u["I"]: newI = E("raw", lo)
            else: lw, br = self.lower(V.decode_lower(lo), pc)
            taken = None
            if br:
                op, l = br; s = lambda v: v - 65536 if v & 0x8000 else v
                it, is_ = self.vi[l["it"]], self.vi[l["is_"]]
                if op in ("B", "BAL"): t = True
                elif op in ("JR", "JALR"): t = True
                else: t = {"IBEQ": it == is_, "IBNE": it != is_, "IBGEZ": s(is_) >= 0, "IBGTZ": s(is_) > 0, "IBLEZ": s(is_) <= 0, "IBLTZ": s(is_) < 0}[op]
                if t: taken = is_ * 8 if op in ("JR", "JALR") else pc + 8 + l["imm11"] * 8
            for kind, r, i, v in lw + uw:
                if kind == "vf":
                    if r: self.vf[r][i] = v
                elif kind == "acc": self.acc[i] = v
                elif r: self.vi[r] = v & 0xFFFF
            if newI is not None: self.I = newI
            if len(self.kicks) > len(self.packets):
                self.packets.append((self.kicks[-1][1] & 0x3FF, dict(self.mem)))
                if len(self.packets) == kicks: return
            nxt = pc + 8
            if pending is not None: nxt, pending = pending, None
            pending = taken if taken is not None else None
            if end: return
            end = bool(u.get("E"))
            pc = nxt
        raise RuntimeError("no end")


def cell(run, mem, a, lane):
    k = ("abs", a & 0x3FF, lane)
    return mem.get(k, E("in", "m%d.%s" % (a & 0x3FF, L[lane])))


def leaves(e, out):
    if e[0] == "in": out.add(e[1])
    elif e[0] not in ("c", "raw", "mfir"):
        for x in e[1:]: leaves(x, out)
    return out


def main():
    micro, prog, caps = sys.argv[1:4]
    want = int(sys.argv[4]) if len(sys.argv) > 4 else 0; vertex = int(sys.argv[5]) if len(sys.argv) > 5 else 4
    d = open(caps, "rb").read(); cap = Cap(d[want * SIZE:(want + 1) * SIZE])
    r = Run(open(micro, "rb").read(), resolve(prog), cap)
    r.go(cap.addr, kicks=min(3, cap.nkick) or 1)
    print("run %d of %d at %04x: %d kicks" % (want, len(d) // SIZE, cap.addr, cap.nkick))
    for at, mem in r.packets:
        a = at
        for _ in range(6):
            t = [r.bits(cell(r, mem, a, i)) for i in range(4)]
            n, eop, pre, prim, flg, nreg = t[0] & 0x7FFF, t[0] >> 15 & 1, t[1] >> 14 & 1, t[1] >> 15 & 0x7FF, t[1] >> 26 & 3, t[1] >> 28 or 16
            regs = [(t[2] if i < 8 else t[3]) >> (4 * (i % 8)) & 15 for i in range(nreg)]
            print("packet at %d: tag at +%d nloop %d eop %d prim %s flg %d regs %s | tag words: %s" % (at, a - at, n, eop, "%03x" % prim if pre else "-", flg, regs, ", ".join(fmt(cell(r, mem, a, i), {}) for i in range(4))))
            if n and flg == 0:
                v = min(vertex, n - 1); base = a + 1 + v * nreg
                used = set()
                es = [[cell(r, mem, base + j, i) for i in range(4)] for j in range(nreg)]
                for x in es:
                    for y in x: leaves(y, used)
                cells = sorted({int(x[1:].split(".")[0]) for x in used if x[0] == "m"})
                far = [x for x in cells if x >= 0x90 and not base <= x < base + nreg]
                names = {}
                for x in cells:
                    for i in range(4):
                        if base <= x < base + nreg: names[E("in", "m%d.%s" % (x, L[i]))] = "b%d.%s" % (x - base, L[i])
                        elif x >= 0x90: names[E("in", "m%d.%s" % (x, L[i]))] = "p%d.%s" % (x - far[0], L[i])
                for j in range(nreg):
                    ok = all(r.bits(es[j][i]) == cap.out[(base + j) * 4 + i] or True for i in range(4))
                    for i in range(4): print("   reg %x.%s = %s" % (regs[j], L[i], fmt(es[j][i], names)[:1500]))
                print("   far area: +%s from the packet" % ([x - base for x in far],))
            a += 1 + (n * nreg if flg == 0 else (n * nreg + 1) // 2 if flg == 1 else n)
            if eop: break


if __name__ == "__main__":
    main()
