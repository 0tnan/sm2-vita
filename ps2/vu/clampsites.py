"""python3 -I clampsites.py: for the programs translated with Play!'s operand clamping, the registers whose clamping
changes a value in the captured runs -> "clamp_regs" in auto/programs.json (used by vu2c.py, VU2C_CLAMP_REGS)"""
import json, os, re, subprocess, sys, tempfile
P = os.path.dirname(os.path.abspath(__file__)); os.chdir(P)
T = tempfile.mkdtemp(prefix="clamp", dir=os.environ.get("TMP_LIVE"))
H = '''
#include <stdio.h>
#include <stdlib.h>
static uint32_t hits[4096]; static int reg_;
static void rep_(void) { for(int i = 0; i < 4096; i++) if(hits[i]) printf("SITE %d %u\\n", i, hits[i]); }
static inline float32x4_t vu_clampn(int site, float32x4_t v) { if(!reg_) { reg_ = 1; atexit(rep_); } float32x4_t c = vu_clampf(v); if(vmaxvq_u32(veorq_u32(vreinterpretq_u32_f32(c), vreinterpretq_u32_f32(v)))) hits[site]++; return c; }
'''
ps = json.load(open("auto/programs.json"))
for x in ps:
    if not x.get("clamp"): continue
    e = dict(os.environ, VU2C_JR=",".join("%x" % j for j in x["jr"]), VU2C_PLAY_CLAMP="1", VU2C_EXIT="auto/exit.json", VU_RTZ="1", VU_FZ="1"); e.pop("VU2C_CLAMP_REGS", None)
    b = "%s/%s" % (T, x["name"])
    subprocess.run([sys.executable, "-I", "vu2c.py", "auto/%s.micro" % x["name"], b + ".c", "%x" % x["entry"]], env=e, check=True, capture_output=True)
    sites = []
    def r(m):
        a = m[1]; q = re.match(r"(?:BC[XYZW]\()?(vf\d+|VF0)", a)
        sites.append(q[1] if q else "Q" if "q_hold" in a else "I"); return "vu_clampn(%d, %s" % (len(sites) - 1, a)
    s = open(b + ".c").read(); i = s.index("void vu_prog("); body = re.sub(r"vu_clampf\(((?:BC[XYZW]\()?\w+)", r, s[i:])
    open(b + ".c", "w").write(s[:i] + H + body)
    subprocess.run(["clang", "-O1", "-w", "-I.", "-fno-math-errno", "-ffp-contract=off", "check.c", b + ".c", "-lm", "-o", b], check=True)
    # truncated like the PS2, and rounded to nearest like the console's NEON (an overflow gives an infinity there)
    out = subprocess.run([b, "auto/%s.caps" % x["name"]], env=e, capture_output=True, text=True).stdout
    out += subprocess.run([b, "auto/%s.caps" % x["name"]], env={k: v for k, v in e.items() if k != "VU_RTZ"}, capture_output=True, text=True).stdout
    hit = {int(l.split()[1]) for l in out.split("\n") if l.startswith("SITE")}
    regs = sorted({sites[k] for k in hit}); x["clamp_regs"] = regs
    print(x["name"], [l.split(";")[0] for l in out.split("\n") if "match" in l], len(sites), "sites,", len(hit), "change something; registers", regs, "=", sum(k in regs for k in sites), "sites kept")
json.dump(ps, open("auto/programs.json", "w"), indent=1)
