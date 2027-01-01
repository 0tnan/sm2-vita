#!/usr/bin/env python3
"""Native VU1 programs for the emulator: copies of ../vu's sources in vu1/
where every XGKICK goes through VU_KICK (the packet is consumed at once, as in
the microcode) and every end of a run leaves the address that follows its E
bit in s->pad[0] (MSCNT starts from there). Also writes vu1/table.h: entries,
code ranges reached and their FNV-1a hash, to recognise the programs.

    python3 -I vu1gen.py"""
import json
import os
import re
import struct
import shutil
import subprocess
import sys

P = os.path.dirname(os.path.abspath(__file__))
S, D = os.path.join(P, "../vu"), os.path.join(P, "vu1")
rd = lambda f: open(os.path.join(S, f)).read()
wr = lambda f, t: open(os.path.join(D, f), "w").write(t)

# ---- translator, with the end addresses
t = rd("vu2c.py")
a = '                if end:\n                    self.commit()\n                    e("    goto L_exit;")'
assert t.count(a) == 1
t = t.replace(a, '                if end:\n                    self.commit()\n                    e("    s->pad[0] = 0x%04x; goto L_exit;" % (pc + 16))')
wr("vu2c.py", t)
for f in ("vudis.py", "vulive.py", "vu2c_stops.py", "vuskel.py"):
    shutil.copy(os.path.join(S, f), os.path.join(D, f))
t = rd("vu_rt.h")
t += """
#ifdef VU_HOST_KICK
void VU_HOST_KICK(vu_state* s, uint32_t* mem, uint32_t addr);
#define VU_KICK(s, a) VU_HOST_KICK((s), mem, (a))
#ifdef VU_AUTO
/* a computed jump to a place that is not translated: the JIT goes on from there */
#define VU2C_JR_MISS(x) (s->pad[2] = (x) | 1)
#endif
#else
#define VU_KICK(s, a) ((s)->kicks[(s)->nkick++ & 63] = (a))
#endif
#if defined(VU_PRECISE) && defined(__arm__)
/* NEON can only round to nearest; the VFP, one number at a time, rounds toward zero like the
 * PS2 (FPSCR is set so in this thread). For the small programs that place copies of textures:
 * a coordinate off by one bit takes the wrong texel. */
#include "../../eerecomp/vfp4.h"
#define VU_LANES(name, op) static inline __attribute__((always_inline)) float32x4_t name(float32x4_t a, float32x4_t b) { float32x4_t r; EE_ANY(r); EE_SM(op, r, a, b, 15, -1); return r; }
VU_LANES(vu_addz, "vadd.f32")
VU_LANES(vu_subz, "vsub.f32")
VU_LANES(vu_mulz, "vmul.f32")
#define vaddq_f32 vu_addz
#define vsubq_f32 vu_subz
#define vmulq_f32 vu_mulz
#define vmlaq_f32(c, a, b) vu_addz(c, vu_mulz(a, b))
#define vmlsq_f32(c, a, b) vu_subz(c, vu_mulz(a, b))
#undef VU_MULL
#undef VU_MLAL
#undef VU_MLSL
#define VU_MULL(a, v, n) vu_mulz(a, vdupq_lane_f32(VU_HALF_OF(v, n), (n) & 1))
#define VU_MLAL(c, a, v, n) vu_addz(c, vu_mulz(a, vdupq_lane_f32(VU_HALF_OF(v, n), (n) & 1)))
#define VU_MLSL(c, a, v, n) vu_subz(c, vu_mulz(a, vdupq_lane_f32(VU_HALF_OF(v, n), (n) & 1)))
#endif
"""
wr("vu_rt.h", t)


def gen(tool, micro, out, *args, **env):
    e = dict(os.environ, **env)
    subprocess.run([sys.executable, "-I", tool, os.path.join(S, "micro-%s.bin" % micro), out, *args], cwd=D, env=e, check=True, stdout=subprocess.DEVNULL)


# same options as ../vu/build.sh
for e in "0298 0338 0288 0308 0de8 1260 01d8 13b0 03e8 0418 2138".split():
    gen("vu2c.py", e, "prog%s.c" % e, e.lstrip("0"))
gen("vu2c.py", "0000a", "prog0000a.c", "0", "--hooks=1b58,1c08,19d8,11b8")
gen("vu2c.py", "0000b", "prog0000b.c", "0", VU2C_PLAY_CLAMP="1")
gen("vu2c.py", "02a8", "prog02a8.c", "2a8", VU2C_JR="03d0,0450,05f0,06b0,0828,0918,0a38")
for e in "0f58 0f88 0ed8 10f8 1128 0f40".split():
    gen("vu2c.py", e, "prog%s.c" % e, e.lstrip("0"), VU2C_PLAY_CLAMP="1")
gen("vu2c.py", "0f58", "clip0f58.c", "1938", VU2C_PLAY_CLAMP="1")
gen("vu2c.py", "1128", "clip10f8.c", "1698", VU2C_PLAY_CLAMP="1", VU2C_END="1cd8")
gen("vu2c_stops.py", "13b0", "slow13b0.c", "vu_slow3589", "13b0,03e8,0418,2138,0f28,1f18,2b48,1408,0600,15f0,2268", "0418,1408,2138")
gen("vu2c_stops.py", "0000b", "slow0000b.c", "vu_slow2941", "0000,0340,0aa0,0dc0,1298", "0340,0c00,0e90,1430", VU2C_PLAY_CLAMP="1")

# ---- the skeletons of the programs that draw the fixed scenery (../src/vu1_scene.cpp)
SKELETONS = {  # micro, starts, {head of a batch: address after its loop}
    "0288": ("auto/0288_5a0258a7.micro", [0x288], {0x338: 0x8D8}),
    "03a0": ("auto/03a0_a95c2586.micro", [0x180], {0x3F8: 0x8D0, 0xB08: 0x1008}),
    "0328": ("auto/0328_835cf1ee.micro", [0x2A8], {0x358: 0x7C0}),
    "0290": ("auto/0290_d9dfb08c.micro", [0xB8], {0x2E8: 0x728}),
    "0308": ("auto/0308_ac560c66.micro", [0x180], {0x338: 0x8B8}),
    "1420": ("auto/1420_a8de079d.micro", [0x11A8], {0x1450: 0x2140}),
    "0380": ("auto/0380_39b74a1b.micro", [0x108], {0x3B0: 0xEF8}),
    "0300": ("auto/0300_8e910ab7.micro", [0x140], {0x358: 0xE50, 0x1078: 0x19F0}),
    "13b0": ("micro-13b0.bin", [0x368, 0x1120], {0x418: 0xF28, 0x1408: 0x1F18, 0x2138: 0x2B48}),
}
SAME = [("0108_a4c80fe0", "0380_39b74a1b", 0x108, 0xFF0), ("0140_cd7f9c6c", "0300_8e910ab7", 0x140, 0x1A68), ("0180_da7b5001", "03a0_a95c2586", 0x180, 0x1810), ("02a8_c3cd898d", "0328_835cf1ee", 0x2A8, 0xF48), ("00b8_e27e939f", "0290_d9dfb08c", 0xB8, 0xEA0),
        ("0288_5a0258a7", "0308_2b867260", 0x288, 0x1260), ("0180_3a622f5d", "0308_ac560c66", 0x180, 0x1078), ("11a8_8e54faaa", "1420_a8de079d", 0x11A8, 0x2230), ("0368_8a67f29f", None, 0x368, 0xFA0), ("1120_cd6e4159", None, 0x1120, 0x2BC0)]


def skeletons():
    raw = lambda f: open(os.path.join(S, f), "rb").read()
    for a, b, lo, hi in SAME:  # the first run is of another program of table.h: the same code
        assert raw("auto/%s.micro" % a)[lo:hi] == raw("auto/%s.micro" % b if b else "micro-13b0.bin")[lo:hi], a
    code = """import sys, vuskel
for name, (micro, starts, heads) in %r.items():
    src, g = vuskel.skeleton(open(%r + "/" + micro, "rb").read(), "vu_skel" + name, starts, heads)
    open("skel%%s.c" %% name, "w").write(src)
    print("skeleton", name, len(g.seen), "pairs")
""" % (SKELETONS, S)
    subprocess.run([sys.executable, "-c", code], cwd=D, env={k: v for k, v in os.environ.items() if not k.startswith("VU2C_")}, check=True)


skeletons()

# ---- hand versions
KICK = re.compile(r"s->kicks\[s->nkick\+\+ & 63\] = ([^;]+);")
ENDS = re.compile(r"(goto out;|return;) /\* (?:ends at|\[E\]) 0x([0-9a-f]+) \*/")
# end of the path that runs to the bottom of vu_prog (no comment at a jump)
LAST = {"hand0298.c": 0x0288, "hand0338.c": 0x06A8, "hand0de8.c": 0x1680, "hand02a8.c": 0x1228, "hand0f58.c": 0x17F0, "hand10f8.c": 0x1D98}


def kicks(t):
    t = re.sub(r"#define KICK\(a\) .*", "#define KICK(a) VU_KICK(s, (uint32_t)(a) & 0xFFFF)", t)
    t = KICK.sub(r"VU_KICK(s, \1);", t)
    return t


for f in sorted(os.listdir(D)):
    if re.match(r"(prog|slow|clip|skel).*\.c$", f):
        p = os.path.join(D, f)
        u = kicks(open(p).read())
        open(p, "w").write(u)
for f in "hand0000a.c hand0000b.c hand0000b_all.c hand0298.c hand0338.c hand0de8.c hand02a8.c hand0f58.c hand10f8.c hand13b0.c hand13b0_all.c".split():
    t = kicks(rd(f))
    t = ENDS.sub(lambda m: "{ s->pad[0] = 0x%04x; %s }" % (int(m.group(2), 16) + 16, m.group(1)), t)
    if f == "hand0000a.c":
        a = """	const uint32_t nk = s->nkick;
	s->kicks[nk & 63] = (uint32_t)(pkt - 1) & 0xFFFF;
	s->kicks[(nk + 1) & 63] = 0x13;
	s->kicks[(nk + 2) & 63] = 0x13;
	s->nkick = nk + 3;
"""
        assert t.count(a) == 1
        t = t.replace(a, "	VU_KICK(s, (uint32_t)(pkt - 1) & 0xFFFF);\n	VU_KICK(s, 0x13);\n	VU_KICK(s, 0x13);\n")
    if f == "hand0000b.c":
        a = "	s->vi[2] = vi2, s->vi[3] = vi3;\n	return 0xFFFF;"
        assert t.count(a) == 1
        t = t.replace(a, "	s->pad[0] = 0x1460;\n" + a)
        a = "static void kick(vu_state* s, uint32_t vi)"
    if f in ("hand0000b.c", "hand13b0.c"):  # kick() has no mem argument
        n = len(re.findall(r"\bkick\(s, ", t))
        t = re.sub(r"\bkick\(vu_state\* s, ", "kick(vu_state* s, uint32_t* mem, ", t)
        t = re.sub(r"\bkick\(s, ", "kick(s, mem, ", t)
        assert n > 0 and "kick(vu_state* s, uint32_t* mem, " in t, f
    if f in LAST:
        i = t.rindex("void vu_prog(")
        head, body = t[:i], t[i:]
        if "\nout:" in body:
            assert body.count("\nout:") == 1
            body = body.replace("\nout:", "\n	s->pad[0] = 0x%04x;\nout:" % (LAST[f] + 16))
        else:
            j = body.rindex("\n}")
            body = body[:j] + "\n	s->pad[0] = 0x%04x;" % (LAST[f] + 16) + body[j:]
        t = head + body
    assert "nkick" not in t.replace("s->nkick = 0", ""), (f, [l for l in t.split("\n") if "nkick" in l])
    wr(f, t)

# ---- how to recognise them
sys.path.insert(0, D)
os.environ["VU2C_JR"] = "03d0,0450,05f0,06b0,0828,0918,0a38"
import vu2c  # noqa: E402

# automatic ones that a version for the GPU stands before (it calls them when it cannot)
MESH = {"0268_6ba3c0d1": "vu_hand0268", "02e8_60030e1e": "vu_hand0268", "0cd0_70c9a208": "vu_hand0de8"}
shutil.copy(os.path.join(S, "hand0268.c"), os.path.join(D, "hand0268.c"))
shutil.copy(os.path.join(S, "loop1b48.h"), os.path.join(D, "loop1b48.h"))

GROUPS = [("0000a", "0000a", ["0000"]), ("0000b", "0000b", ["0000"]), ("0298", "0298", ["0298"]), ("0338", "0338", ["0288", "0308", "0338"]),
          ("0de8", "0de8", ["0de8", "1260"]), ("02a8", "02a8", ["02a8"]), ("0f58", "0f58", ["0ed8", "0f58", "0f88"]),
          ("10f8", "10f8", ["0f40", "10f8", "1128"]), ("13b0", "13b0", ["03e8", "0418", "13b0", "2138"])]


def ranges(code, entries, jr):
    os.environ["VU2C_JR"] = jr
    g = vu2c.Gen(code, [int(x, 16) for x in entries])
    g.run()
    seen = sorted(set(g.seen) | {p + 8 for p in g.seen if code[p + 7] >> 6 & 1})
    out = []
    for p in seen:
        if out and out[-1][1] == p:
            out[-1][1] = p + 8
        else:
            out.append([p, p + 8])
    return out


M32 = 0xFFFFFFFF
FNV = 0x100000001B3


def chunk_hash(code, c):  # ChunkHash of ../src/vu1_native.cpp
    w = struct.unpack_from("<64I", code, c * 256)
    a = [0x811C9DC5 + j for j in range(4)]
    for k in range(64):
        a[k & 3] = ((a[k & 3] ^ w[k]) * 0x01000193) & M32
    return ((a[2] * 0x01000193 & M32) ^ a[3]) << 32 | (a[0] * 0x01000193 & M32) ^ a[1]


def program_hash(code, r):  # Matches of ../src/vu1_native.cpp
    h = 0xCBF29CE484222325
    for lo, hi in r:
        a = lo
        while a < hi:
            if a % 256 == 0 and hi - a >= 256:
                h = ((h ^ chunk_hash(code, a // 256)) * FNV) & (1 << 64) - 1
                a += 256
            else:
                h = ((h ^ int.from_bytes(code[a:a + 8], "little")) * FNV) & (1 << 64) - 1
                a += 8
    return h


rows, decl, known = [], [], set()


def add(name, fn, code, entries, r):
    mask = 0
    for lo, hi in r:
        for c in range(lo // 256, (hi - 1) // 256 + 1):
            mask |= 1 << c
    decl.append("static const uint16_t range_%s[] = {%s, 0xFFFF};" % (name, ", ".join("0x%04x, 0x%04x" % tuple(x) for x in r)))
    decl.append("extern \"C\" void %s(vu_state*, uint32_t*, uint32_t);" % fn)
    for e in entries:
        rows.append("	{\"%s\", %s, 0x%s, range_%s, 0x%016xull, 0x%016xull}," % (name, fn, e, name, mask, program_hash(code, r)))


for name, micro, entries in GROUPS:
    code = open(os.path.join(S, "micro-%s.bin" % micro), "rb").read()
    r = ranges(code, entries, "03d0,0450,05f0,06b0,0828,0918,0a38" if name == "02a8" else "")
    add(name, "vu_hand" + name, code, entries, r)
    known |= {(e, program_hash(code, r)) for e in entries}
    print(name, "%d pairs in %d ranges" % (sum(b - a for a, b in r) // 8, len(r)))

# ---- all the others: automatic translations checked by ../vu/vuauto.py
A = os.path.join(D, "auto")
os.makedirs(A, exist_ok=True)
groups = {}
for x in json.load(open(os.path.join(S, "auto/programs.json"))):
    if x.get("ok"):
        groups.setdefault((x["hash"], str(x["ranges"])), []).append(x)
HAND = {e for _, _, es in GROUPS for e in es}
files = set()
PRECISE = "2fb8 33e8 3680 38d0 3c00".split()  # see VU_PRECISE
for h, xs in sorted(groups.items()):
    x = xs[0]
    entries = ["%04x" % y["entry"] for y in xs]
    code = open(os.path.join(S, "auto", x["name"] + ".micro"), "rb").read()
    # already written by hand? (those cover the union of several entries)
    left = []
    for e in entries:
        hand = [g for g in GROUPS if e in g[2]]
        if hand:
            hc = open(os.path.join(S, "micro-%s.bin" % hand[0][1]), "rb").read()
            if all(code[lo:hi] == hc[lo:hi] for lo, hi in x["ranges"]):
                continue
        left.append(e)
    if not left:
        continue
    name = "auto_" + x["name"]
    out = os.path.join("auto", x["name"] + ".c")
    env = dict(os.environ, VU2C_JR=",".join("%x" % j for j in x["jr"]))
    env.pop("VU2C_PLAY_CLAMP", None)
    if x["clamp"]:
        env["VU2C_PLAY_CLAMP"] = "1"
        env["VU2C_CLAMP_REGS"] = ",".join(sorted({r for y in xs for r in y.get("clamp_regs", [])}))  # ../vu/clampsites.py
    env["VU2C_EXIT"] = os.path.join(S, "auto/exit.json")  # ../vu/vuexit.py
    subprocess.run([sys.executable, "-I", "vu2c.py", os.path.join(S, "auto", x["name"] + ".micro"), "auto.tmp", *left], cwd=D, env=env, check=True, stdout=subprocess.DEVNULL)
    t = kicks(open(os.path.join(D, "auto.tmp")).read()).replace("void vu_prog(", "void vu_%s(" % name)
    assert "nkick" not in t
    if x["name"].split("_")[0] in PRECISE:
        t = "#define VU_PRECISE 1\n" + t
    if "L_1b48:;\n    /* 1b48 c0   subaw.xyz acc, vf00, vf00                ilw.x vi11, 0(vi09) */" in t:
        # the main loop of the people in the streets, by hand (../vu/loop1b48.h)
        assert t.count("goto F_1b48;") == 1
        t = t.replace("goto F_1b48;", "{ LOOP1B48_HERE(turns) goto F_1b48; }").replace('#include "vu_rt.h"\n', '#include "vu_rt.h"\n#include "../loop1b48.h"\n', 1)
    p = os.path.join(D, out)
    if not os.path.exists(p) or open(p).read() != t:
        wr(out, t)
    files.add(x["name"] + ".c")
    add(name, MESH.get(x["name"], "vu_" + name), code, left, [tuple(r) for r in x["ranges"]])
os.path.exists(os.path.join(D, "auto.tmp")) and os.unlink(os.path.join(D, "auto.tmp"))
for f in os.listdir(A):  # programs of a former run
    if f.endswith(".c") and f not in files:
        os.unlink(os.path.join(A, f))
print(len(files), "automatic programs,", len(rows), "entries in all")
wr("table.h", "// generated by vu1gen.py\n" + "\n".join(decl) + "\nstatic const struct VU1_PROGRAM\n{\n	const char* name;\n	void (*run)(vu_state*, uint32_t*, uint32_t);\n	uint16_t entry;\n	const uint16_t* ranges;\n	uint64_t chunks; // of 256 bytes, that it touches\n	uint64_t hash;\n} g_programs[] = {\n" + "\n".join(rows) + "\n};\n")
