"""python3 -I fastcheck.py <dir> [names...]: every automatic program, translated with the settings of port/vu1gen.py by the
translator as it was (VU2C_FAST=0) and with the second version of the loops, both run on the captured runs. Rounding
toward zero: Play!'s bits. To nearest (the Vita's): the same count of exact and near words for both."""
import json, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
P = os.path.dirname(os.path.abspath(__file__)); os.chdir(P)
D = sys.argv[1]; os.makedirs(D, exist_ok=True)
groups = {}
for x in json.load(open("auto/programs.json")):
    if x.get("ok"): groups.setdefault((x["hash"], str(x["ranges"])), []).append(x)
KEPT = " ".join(json.load(open("auto/exit.json")))
sh = lambda c, env=None: subprocess.run(c, env=env, capture_output=True, text=True)

def one(xs):
    x = xs[0]; n = x["name"]; out = {}
    env = dict(os.environ, VU2C_JR=",".join("%x" % j for j in x["jr"]), VU2C_EXIT="auto/exit.json"); env.pop("VU2C_PLAY_CLAMP", None)
    if x["clamp"]: env.update(VU2C_PLAY_CLAMP="1", VU2C_CLAMP_REGS=",".join(sorted({r for y in xs for r in y.get("clamp_regs", [])})))
    for v in "01":
        c = "%s/%s_%s.c" % (D, n, v)
        r = sh([sys.executable, "-I", "vu2c.py", "auto/%s.micro" % n, c, *["%x" % y["entry"] for y in xs]], dict(env, VU2C_FAST=v))
        if r.returncode: return n, "translator: " + r.stderr[-300:], 0, 0
        r = sh(["clang", "-O1", "-w", "-I.", "-fno-math-errno", "-ffp-contract=off", "-include", "autocheck.h", *(["-DVU_COUNT_FAST"] if v == "1" else []), "check.c", c, "-lm", "-o", c + ".x"])
        if r.returncode: return n, "clang: " + r.stderr[:400], 0, 0
        for y in xs:
            for z in "10":
                e = {k: w for k, w in os.environ.items() if k != "VU_RTZ"}; e.update(VU_FZ="1", VU_KEPT=KEPT)
                if z == "1": e["VU_RTZ"] = "1"
                out[v, y["name"], z] = sh([c + ".x", "auto/%s.caps" % y["name"]], e).stdout
        os.unlink(c + ".x")
    bad = []
    for y in xs:
        for z in "10":
            a, b = out["0", y["name"], z], out["1", y["name"], z]
            if a != b or not b.strip(): bad.append("%s rtz=%s: old %s | new %s" % (y["name"], z, a.strip().split("\n")[-1], b.strip().split("\n")[-1]))
    last = out["1", x["name"], "1"].strip().split("\n")[-1]
    return n, "; ".join(bad) or "same", len(re.findall(r"^F_", open("%s/%s_1.c" % (D, n)).read(), re.M)), last

gs = [g for g in groups.values() if len(sys.argv) < 3 or any(y["name"] in sys.argv[2:] for y in g)]
with ThreadPoolExecutor(8) as ex: res = list(ex.map(one, gs))
good = [r for r in res if r[1] == "same"]
print("%d programs, %d the same, %d loops in all" % (len(res), len(good), sum(r[2] for r in res)))
for r in res:
    if r[1] != "same": print("  ", r[0], r[1][:600])
part = [r for r in good if not re.match(r"(\d+)/\1 ", str(r[3]))]
print("not all runs as Play! (old and new alike):", len(part), [(r[0], str(r[3])[:14]) for r in part][:12])
