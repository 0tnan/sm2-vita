"""python3 -I a9auto.py <dir> <_0|_1> "<extra gcc flags>" [runs] [names...]: the Vita's flags (port/vpk.sh), run in the A9 model on the captured
runs, weighted by what each program costs in the game. NEON -> core moves counted 3 and 12 cycles."""
import json, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
P = os.path.dirname(os.path.abspath(__file__)); os.chdir(P)
D, V, X = sys.argv[1], sys.argv[2], sys.argv[3].split(); runs = sys.argv[4] if len(sys.argv) > 4 else "12"
W = {"0360_a0c30d6c": 1.083, "0300_9aeb3d9f": .48, "0370_ea6026cc": .402, "0308_2b867260": .361, "02e8_60030e1e": .296, "0380_39b74a1b": .295, "0348_d6831c22": .266, "03a0_a95c2586": .219, "0308_ac560c66": .188, "02c8_e216f881": .168, "0288_5a0258a7": .149, "0260_b159a712": .14}
names = sys.argv[5:] or list(W)
G = "../../tools/vitasdk/bin/arm-vita-eabi-"
A9 = "-O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -ffreestanding -fno-math-errno -fno-strict-aliasing -w -I%s -funsafe-math-optimizations" % os.environ.get("RT", ".")
def one(n):
    b = "%s/%s%s" % (D, n, V)
    tag = b + "." + re.sub(r"\W", "", "".join(X))[:40] + os.path.basename(os.environ.get("RT", ""))
    q = subprocess.run([G + "gcc", *A9.split(), *X, "-c", b + ".c", "-o", tag + ".o"], capture_output=True, text=True)
    if q.returncode: return n, "gcc " + q.stderr[:300], 0, 0, 0
    subprocess.run([G + "ld", "-Ttext=0x10000", "-e", "vu_prog", tag + ".o", "-o", tag + ".elf"], check=True, capture_output=True)
    q = subprocess.run(["../../.venv/bin/python", "-I", "a9run.py", tag + ".elf", "auto/%s.caps" % n, runs], capture_output=True, text=True, env=dict(os.environ, A9_PER_RUN="1"))
    t = q.stdout; m = re.search(r"per VU pair: ([\d.]+) \(optimistic\) to ([\d.]+)", t); g = re.search(r"(\d+/\d+) runs give", t) or re.search(r"(\d+/\d+)", t)
    ipp = re.search(r"instruction pair: ([\d.]+)", t)
    mv = re.search(r"neon->core move\s+([\d.]+) %", t)
    return n, g and g[1], float(ipp[1]) if ipp else 0, float(m[1]) if m else 0, float(mv[1]) if mv else 0
s = [0, 0]; T = 0
with ThreadPoolExecutor(8) as ex:
    for n, g, i, lo, mv in ex.map(one, names):
        c = lo + i * mv / 100 * 9
        print("  %-15s %-8s %5.2f k instructions/run, %5.2f cycles (%.2f with slow moves), moves to core %.1f %%" % (n, g, i, lo, c, mv))
        w = W.get(n, .1); s[0] += w * lo; s[1] += w * c; T += w
print("%s %s: weighted %.2f k cycles per run, %.2f with slow moves" % (V, sys.argv[3], s[0] / T, s[1] / T))
