"""Per-vblank and per-game-frame rates between [PROBE] lines.
Usage: python3 rates.py err.txt [step_s]   (one row per step, default 3 s)"""
import re, sys
rows = []
for l in open(sys.argv[1], errors="replace"):
    m = re.match(r"\[PROBE\] t=(\d+) (video=.*)", l)
    if m:
        rows.append((int(m.group(1)), {k: int(v) for k, v in (kv.split("=") for kv in m.group(2).split())}))
step = float(sys.argv[2]) * 1000 if len(sys.argv) > 2 else 3000
prev = rows[0]
print("    t   vbl/s fps(emu)  EE/vbl(M) idle%  EE/frame(M)  VU1/frame  tri/frame  spr/frame  IOP/vbl")
for t, d in rows[1:]:
    if t - prev[0] < step:
        continue
    pt, p = prev
    dv = d["vbl"] - p["vbl"] or 1
    df = d["dispfb"] - p["dispfb"] or 1
    ee = d["ee"] - p["ee"]; idle = d["idle"] - p["idle"]
    print("%6d %6.0f %7.1f %9.2f %6.1f %10.2f %10.0f %9.0f %9.0f %8.0f" % (
        t / 1000, dv * 1000 / (t - pt), 50.0 * df / dv, ee / dv / 1e6, 100.0 * idle / max(ee + idle, 1),
        ee / df / 1e6, (d["vu1"] - p["vu1"]) / df, (d["tri"] - p["tri"]) / df, (d["spr"] - p["spr"]) / df,
        (d["iop"] - p["iop"]) / dv))
    prev = (t, d)
