#!/usr/bin/env python3
"""recette.json: where, on the disc, is what the captures of this project hold. Addresses, sizes and lists of registers,
no code of the game. To be run again when a program or a block is added to the captures.

    python3 -I releve.py"""
import glob, json, os, struct, sys
P = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, P)
import disque
R = os.path.join(P, "../.."); V = R + "/vu"
rd = lambda p: open(p, "rb").read()
D = disque.Disc({n: rd(R + "/disc/" + n) for n in disque.NEEDED})
out = {"disc": {n: [len(b), disque.sha1(b)] for n, b in sorted(D.files.items())}}

# ---- VU1: the set of each captured memory
progs = [x for x in json.load(open(V + "/auto/programs.json")) if x.get("ok")]
micro = {}
for x in progs:
    m = rd(V + "/auto/%s.micro" % x["name"])
    k = [k for k in range(len(D.sets)) if all(D.micro(k)[lo:hi] == m[lo:hi] for lo, hi in x["ranges"])]
    assert k, x["name"]
    # several sets can hold the same program: the one the memory had
    micro["auto/%s.micro" % x["name"]] = max(k, key=lambda k: sum(D.micro(k)[i:i + 8] == m[i:i + 8] for i in range(0, 16384, 8) if any(m[i:i + 8])))
for f in sorted(glob.glob(V + "/micro-*.bin")):
    m = rd(f)
    whole = [k for k, (a, c) in enumerate(D.sets) if a == 0 and m[:len(c)] == c]
    near = max(range(len(D.sets)), key=lambda k: sum(D.micro(k)[i:i + 8] == m[i:i + 8] for i in range(0, 16384, 8) if any(m[i:i + 8])))
    micro[os.path.basename(f)] = whole[0] if whole else near
    print(os.path.basename(f), "set", micro[os.path.basename(f)], "" if whole else "(not whole)")
out["micro"] = micro
out["programs"] = [{k: x[k] for k in ("name", "entry", "ok", "clamp", "clamp_regs", "jr", "ranges", "hash") if k in x} for x in progs]
out["exit"] = json.load(open(V + "/auto/exit.json"))

# ---- the blocks of the IOP translated ahead of time
blocks = {}
for p in sorted(glob.glob(P + "/../iop/blocks/*.blk")):
    d = rd(p); o = 0
    while o + 8 <= len(d):
        b, n = struct.unpack_from("<2I", d, o); blocks[b, d[o + 8:o + 8 + 4 * n]] = 1; o += 8 + 4 * n
own = 0
def source(good, code):
    """nothing when the disc gives it; else the words: the small system that Play! writes itself, and the jumps to the
    functions of other modules, made when they are loaded"""
    global own
    if good: return []
    own += 1; return [code.hex()]
out["iop"] = [[b, len(c) // 4] + source(D.iop(b, len(c)) == c, c) for b, c in sorted(blocks)]

# ---- the blocks of the JIT's cache
out["cache"] = []; d = rd(P + "/../blocs/blocs.bin"); o = 0
while o < len(d):
    kind, a, x, n = struct.unpack_from("<4I", d, o); c = d[o + 16:o + 16 + 4 * n]; o += 16 + 4 * n
    e = [kind, a, x, n]
    if kind == 0: e += source(D.iop(a, len(c)) == c, c)
    elif kind == 2: e += [next(k for k in range(len(D.sets)) if D.micro(k)[a:a + len(c)] == c and D.sets[k][0] <= a)]
    elif kind == 1: e += [D.elf.index(c)]
    else: e += source(disque.text(D.elf, a, len(c)) == c, c)
    out["cache"].append(e)
line = lambda v: "[\n" + ",\n".join(json.dumps(x, separators=(",", ":")) for x in v) + "\n]"
with open(P + "/recette.json", "w") as f:
    f.write("{\n" + ",\n".join('"%s": %s' % (k, line(v) if k in ("programs", "iop", "cache") else json.dumps(v)) for k, v in out.items()) + "\n}\n")
print("%d VU1 memories, %d programs, %d blocks of the IOP, %d of the cache; %d not from the disc" % (len(micro), len(progs), len(out["iop"]), len(out["cache"]), own))
