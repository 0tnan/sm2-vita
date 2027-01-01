"""Check a hand-written reading of VU program 0x0298 against the microcode.

Runs the four paths symbolically (vusym.py), evaluates every packet word with
random inputs and names it from a model written in Python (box corners,
S/T, face colours). Usage: python3 -I ident0298.py <dir of vu/>
"""
import math, random, struct, sys
sys.path.insert(0, sys.argv[1])
import vusym
from vusym import E

code = open(sys.argv[1] + "/micro-0298.bin", "rb").read()
timing = vusym.resolve(sys.argv[1] + "/prog0298.c")
random.seed(7)
env = {}
def val(name):
    if name not in env:
        env[name] = random.uniform(0.3, 2.0) * random.choice((1, -1))
    return env[name]

def ev(e):
    if not isinstance(e, E):
        return ("vi", str(e))
    op = e[0]
    if op == "in": return val(e[1])
    if op == "c": return e[1]
    if op == "vi": return ("vi", str(e[1]))
    if op == "ftoi0":
        a = e[1]
        if a[0] == "min" and a[2] == E("c", 255.0) and a[1][0] == "max" and a[1][2] == E("c", 0.0):
            return ("col", ev(a[1][1]))
        return ev(a)
    a = [ev(x) for x in e[1:]]
    if op == "add": return a[0] + a[1]
    if op == "sub": return a[0] - a[1]
    if op == "mul": return a[0] * a[1]
    if op == "div": return a[0] / a[1]
    if op == "neg": return -a[0]
    if op == "sqrt": return math.sqrt(abs(a[0]))
    if op == "max": return max(a)
    if op == "min": return min(a)
    if op in ("itof0", "abs"): return abs(a[0]) if op == "abs" else a[0]
    if op == "ftoi4": return a[0] * 16
    if op == "mfir": return ("vi", "mfir")
    raise Exception(op)

def run(dec):
    s = vusym.Sym(code, timing)
    s.vi[7] = ("rel", ("item", 0)); s.vi[4] = ("rel", ("pkt", 0))
    s.run(0x0338, 0x1dc0, dec)
    out = {}
    for pc, a, i, v in s.stores:
        out[(a[1], i)] = ev(v)
    return out

# canonical model (same random env)
I = struct.unpack("<f", struct.pack("<I", 0x38000080))[0]
def item(q, l): return val("item[%d].%s" % (q, "xyzw"[l]))
def m(a, l): return val("m%d.%s" % (a, "xyzw"[l]))
def vfr(r, l): return val("vf%02d.%s" % (r, "xyzw"[l]))
def canon(near):
    k = 1.0 if not near else m(48, 2)
    P = (item(0, 0), item(1, 0), item(0, 1))
    cw, cz = item(1, 3) * I - 1, item(1, 2) * I - 1
    a = (cw, 0, cz); b = (-cz, 0, cw)
    hw, hd, h = item(3, 0) * 0.5, item(3, 1) * 0.5, item(1, 1)
    C = {}
    for sa in (1, -1):
        for sb in (1, -1):
            for top in (0, 1):
                v = [P[j] + sa * a[j] * hw + sb * b[j] * hd for j in range(3)]
                v[1] += top * h
                clip = [m(1013, j) * v[0] + m(1014, j) * v[1] + m(1015, j) * v[2] + m(1016, j) for j in range(4)]
                scr = [m(16, j) * clip[3] + m(1012, j) * clip[j] for j in range(4)]
                q = 1 / scr[3]
                C[(sa, sb, top)] = ((scr[0] * q * 16, scr[1] * q * 16, scr[2] * q * k * 16), q)
    S = {"s0": item(3, 3) * m(1017, 3), "s2": item(3, 2) * m(1017, 3)}
    S["s1"] = S["s0"] + item(3, 1) * vfr(8, 2)
    S["s3"] = S["s2"] + item(3, 0) * vfr(8, 0)
    t0 = struct.unpack("<f", struct.pack("<I", 0xbe4ccccd))[0]  # the microcode's -0.2
    T = {"t0": t0, "t1": h * vfr(8, 1) + t0, "0": 0.0}
    # colors
    ybase = P[1]
    g = {}
    for top in (0, 1):
        y = min(ybase + top * h, m(1018, 3))
        g[top] = [m(1018, j) + m(1017, j) * y for j in range(3)]
    d = [vfr(9, 0) - P[0], vfr(9, 1) - P[1], vfr(9, 2) - P[2]]
    dist = math.sqrt(abs(d[0] ** 2 + d[1] ** 2 + vfr(2, 0) * d[2] ** 2))
    fog = min(max((dist - m(47, 0)) * m(47, 1), 0), m(47, 3))
    cols = {}
    for nn, (u, w) in {"a": (cw, cz), "b": (-cz, cw), "-a": (-cw, -cz), "-b": (cz, -cw)}.items():
        N = [m(30, j) * u + m(32, j) * w for j in range(4)]
        for mode in ("max", "min"):
            Nc = [max(x, 0) if mode == "max" else min(x, 0) for x in N]
            for sign in (1, -1):
                L = [sign * sum(vfr(4 + r, j) * Nc[r] for r in range(4)) for j in range(3)]
                for top in (0, 1):
                    base = [L[j] + g[top][j] for j in range(3)]
                    cols[("N%s" % nn, mode, sign, "top" if top else "bot", "nofog")] = base
                    cols[("N%s" % nn, mode, sign, "top" if top else "bot", "fog")] = [base[j] + (vfr(3, j) - base[j]) * fog for j in range(3)]
    return C, S, T, cols

def close(x, y):
    return isinstance(x, float) and isinstance(y, float) and abs(x - y) <= 1e-9 * max(1, abs(x), abs(y))

paths = {"A": {0x418: False, 0x450: True, 0x4c0: False, 0x4e0: False},
         "B": {0x418: False, 0x450: True, 0x4c0: False, 0x4e0: True},
         "C": {0x418: False, 0x450: True, 0x4c0: True, 0x11c0: False},
         "D": {0x418: False, 0x450: True, 0x4c0: True, 0x11c0: True}}
for near in (False, True):
    C, S, T, cols = canon(near)
    for name, dec in paths.items():
        dec = dict(dec); dec[0x450] = not near
        out = run(dec)
        print("== path %s %s" % (name, "near" if near else "far"))
        for vtx in range(12):
            base = 3 * vtx + 1
            xyz = tuple(out.get((base + 2, j)) for j in range(3))
            cn = [k for k, (p, q) in C.items() if all(close(xyz[j], p[j]) for j in range(3))]
            st = tuple(out.get((base, j)) for j in range(3))
            qn = [k for k, (p, q) in C.items() if close(st[2], q)]
            sq = st[2]
            sn = [n for n, v in S.items() if isinstance(st[0], float) and close(st[0], v * sq)] or (["0"] if st[0] == 0 else ["?%r" % (st[0],)])
            tn = [n for n, v in T.items() if isinstance(st[1], float) and close(st[1], v * sq)] or ["?%r" % (st[1],)]
            if st[2] == 1.0 or (isinstance(st[2], float) and close(st[2], 1.0)):
                qn = ["1"]
            col = out.get((base + 1, 0))
            if isinstance(col, tuple) and col[0] == "col":
                cl = [k for k, v in cols.items() if all(isinstance(out[(base + 1, j)], tuple) and close(out[(base + 1, j)][1], v[j]) for j in range(3))]
            else:
                cl = ["const %s" % (col,)]
            adc = out.get((base + 2, 3))
            print("  v%-2d xyz=%s q=%s st=(%s,%s) col=%s adc=%s" % (vtx, cn, qn, sn, tn, cl[:2], adc if not isinstance(adc, tuple) else "clip"))
