"""python3 -I live_test.py [names...]: every automatic program, as before and with VU2C_EXIT, on its captured runs"""
import json, os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
P = os.path.dirname(os.path.abspath(__file__)); os.chdir(P)
T = tempfile.mkdtemp(prefix="live", dir=os.environ.get("TMP_LIVE"))
kept = " ".join(x for x in json.load(open("auto/exit.json")) if x[:2] == "vf" or x[:3] == "acc")
def one(x):
    r = []
    for new in (0, 1):
        env = dict(os.environ, VU2C_JR=",".join("%x" % j for j in x["jr"]), VU_RTZ="1", VU_FZ="1", VU_KEPT=kept)
        env.pop("VU2C_PLAY_CLAMP", None); env.pop("VU2C_EXIT", None)
        if x["clamp"]: env["VU2C_PLAY_CLAMP"] = "1"
        env.pop("VU2C_CLAMP_REGS", None)
        if new: env["VU2C_EXIT"] = "auto/exit.json"; env["VU2C_CLAMP_REGS"] = ",".join(x.get("clamp_regs", []))
        b = "%s/%s_%d" % (T, x["name"], new)
        q = subprocess.run([sys.executable, "-I", "vu2c.py", "auto/%s.micro" % x["name"], b + ".c", "%x" % x["entry"]], env=env, capture_output=True, text=True)
        if q.returncode: r.append("gen: " + q.stderr.strip().split("\n")[-1]); continue
        q = subprocess.run(["clang", "-O1", "-w", "-I.", "-fno-math-errno", "-ffp-contract=off", "check.c", b + ".c", "-lm", "-o", b], capture_output=True, text=True)
        if q.returncode: r.append("clang: " + q.stderr[:200]); continue
        q = subprocess.run([b, "auto/%s.caps" % x["name"]], env=env, capture_output=True, text=True)
        l = q.stdout.strip().split("\n"); r.append(l[-1].split(";")[0] + (" | " + l[0].strip()[:110] if len(l) > 1 else "")); os.unlink(b)
    return x["name"], r
ps = [x for x in json.load(open("auto/programs.json")) if x.get("ok") and (len(sys.argv) < 2 or x["name"] in sys.argv[1:])]
bad = n = 0
with ThreadPoolExecutor(8) as ex:
    for name, r in ex.map(one, ps):
        n += 1
        if r[0].split(" ")[0] != r[1].split(" ")[0] or len(set(r[1].split(" ")[0].split("/"))) > 1: bad += 1; print(name, "| before:", r[0], "| now:", r[1])
print(n, "programs,", bad, "with a difference;", T)
