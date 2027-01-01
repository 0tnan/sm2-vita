#!/usr/bin/env python3
"""Every VU1 program met in the captured scenes, translated automatically.

    python3 -I vuauto.py list                what live/*/ holds
    python3 -I vuauto.py make [jobs]         auto/<id>.c, kept if every captured run
                                             gives Play!'s bits; auto/programs.json

live/<scene>/<entry>-<code>.bin: SM2_VU1_CAP records written by a Play! built
with -DSM2_CHECK_UNPACK and run with SM2_VU_DUMP=live/<scene>. A program is an
entry address and the code reachable from it."""
import glob, hashlib, json, os, re, struct, subprocess, sys
from concurrent.futures import ProcessPoolExecutor
P = os.path.dirname(os.path.abspath(__file__)); os.chdir(P); sys.path.insert(0, P)
REGS = 128 * 4 + 16 + 64 + 16 * 4  # SM2_VU_REGS
HEAD = 16 + 60 * 4
REC = HEAD + 2 * REGS + 3 * 16384
MICRO = HEAD + 2 * REGS


def fnv(code, ranges):
    h = 0xCBF29CE484222325
    for lo, hi in ranges:
        for i in range(lo, hi, 4):
            h = ((h ^ int.from_bytes(code[i:i + 4], "little")) * 0x100000001B3) & (1 << 64) - 1
    return h


def ranges_of(g, code):
    seen = sorted(set(g.seen) | {p + 8 for p in g.seen if code[p + 7] >> 6 & 1})
    out = []
    for p in seen:
        if out and out[-1][1] == p: out[-1][1] = p + 8
        else: out.append([p, p + 8])
    return out


def explore(code, entry, jr=()):
    import vu2c
    os.environ["VU2C_JR"] = ",".join("%x" % x for x in jr)
    g = vu2c.Gen(code, [entry]); g.explore()
    return ranges_of(g, code)


def scan(path):
    """identity -> list of (path, record number, instructions run)"""
    out, cache = {}, {}
    with open(path, "rb") as f:
        for n in range(os.path.getsize(path) // REC):
            f.seek(n * REC); d = f.read(REC)
            entry, _, cycles = struct.unpack_from("<3I", d)
            code = d[MICRO:MICRO + 16384]
            entry &= 0x3FF8
            for r, h in cache.get(entry, []):
                if fnv(code, r) == h: break
            else:
                try: r = explore(code, entry)
                except Exception as e: print(path, n, repr(e)); continue
                h = fnv(code, r); cache.setdefault(entry, []).append((r, h))
            out.setdefault((entry, h), []).append((path, n, cycles))
    return out


LIVE, OUT = os.environ.get("VUAUTO_LIVE", "live"), os.environ.get("VUAUTO_OUT", "auto")


def programs():
    files = sorted(glob.glob(LIVE + "/*/*.bin")); all_ = {}
    with ProcessPoolExecutor() as ex:
        for r in ex.map(scan, files):
            for k, v in r.items(): all_.setdefault(k, []).extend(v)
    return all_


def build(job):
    (entry, h), runs = job
    name = "%04x_%08x" % (entry, h & 0xFFFFFFFF); base = OUT + "/" + name
    # captures: the longest runs and some of the others
    runs = sorted(runs, key=lambda r: -r[2]); runs = runs[:12] + runs[12::max(1, len(runs) // 24)]
    with open(base + ".caps", "wb") as o:
        for p, n, _ in runs:
            with open(p, "rb") as f: f.seek(n * REC); d = f.read(REC)
            o.write(d)
    code = d[MICRO:MICRO + 16384]; open(base + ".micro", "wb").write(code)
    res = {"name": name, "entry": entry, "runs": len(runs), "cycles": sum(r[2] for r in runs)}
    jr, clamp = set(), 0
    try:
        for attempt in range(40):
            env = dict(os.environ, VU2C_JR=",".join("%x" % x for x in sorted(jr)), VU_RTZ="1", VU_FZ="1")
            if clamp: env["VU2C_PLAY_CLAMP"] = "1"
            else: env.pop("VU2C_PLAY_CLAMP", None)
            r = subprocess.run([sys.executable, "-I", "vu2c.py", base + ".micro", base + ".c", "%x" % entry], env=env, capture_output=True, text=True)
            if r.returncode: return dict(res, error=r.stderr.strip().split("\n")[-1])
            t = open(base + ".c").read()
            if env.get("VU_PACKETS"):  # captures with a hash of each packet when it leaves (live2)
                open(base + ".c", "w").write(re.sub(r"(s->kicks\[s->nkick\+\+ & 63\] = )(\w+);", r"\1Sm2PacketHash(mem, \2);", t))
            miss = "VU2C_JR_MISS" in t
            r = subprocess.run(["clang", "-O1", "-w", "-I.", "-fno-math-errno", "-ffp-contract=off", "-include", "autocheck.h", "check.c", base + ".c", "-lm", "-o", base + ".x"], capture_output=True, text=True)
            if r.returncode: return dict(res, error="clang: " + r.stderr[:300])
            r = subprocess.run([base + ".x", base + ".caps"], env=env, capture_output=True, text=True, timeout=100)
            new = {int(x, 16) for x in re.findall(r"^JRMISS ([0-9a-f]+)", r.stderr + r.stdout, re.M)} - jr
            if miss and new: jr |= new; continue
            last = r.stdout.strip().split("\n")[-1]; m = re.match(r"(\d+)/(\d+) runs match; .*wrong (\d+)", last)
            if m and m[1] == m[2]:
                import vu2c
                rg = explore(code, entry, sorted(jr))
                r = subprocess.run([base + ".x", base + ".caps"], env={k: v for k, v in env.items() if k != "VU_RTZ"}, capture_output=True, text=True)
                return dict(res, ok=1, clamp=clamp, jr=sorted(jr), ranges=rg, hash="%016x" % fnv(code, rg), pairs=sum(b - a for a, b in rg) // 8, check=last, nearest=r.stdout.strip().split("\n")[-1])
            if not clamp: clamp = 1; continue
            return dict(res, error="check: " + (last if m else "exit %d %s" % (r.returncode, r.stderr[-200:])), first=r.stdout.split("\n")[0][:240])
        return dict(res, error="too many JR targets")
    finally:
        for x in (".x",):
            if os.path.exists(base + x): os.unlink(base + x)


if __name__ == "__main__":
    ps = programs()
    print(len(ps), "programs,", sum(len(v) for v in ps.values()), "runs")
    if sys.argv[1] == "list":
        for (e, h), v in sorted(ps.items()): print("%04x %016x %4d runs, up to %d instructions, %s" % (e, h, len(v), max(r[2] for r in v), sorted({r[0].split("/")[1] for r in v})))
    else:
        os.makedirs(OUT, exist_ok=True)
        with ProcessPoolExecutor(int(sys.argv[2]) if len(sys.argv) > 2 else 7) as ex: res = list(ex.map(build, sorted(ps.items(), key=lambda k: -sum(r[2] for r in k[1]))))
        json.dump(res, open(OUT + "/programs.json", "w"), indent=1)
        good = [r for r in res if r.get("ok")]
        print("%d good (%d with clamps), %d refused" % (len(good), sum(r["clamp"] for r in good), len(res) - len(good)))
        for r in res:
            if not r.get("ok"): print(r["name"], r["runs"], "runs", r["cycles"], r["error"], r.get("first", ""))
