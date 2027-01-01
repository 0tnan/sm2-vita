#!/usr/bin/env python3
"""armcheck.py [jobs] [name...]: the automatic programs as built for the console (../port/vu1/auto, same
flags as vpk.sh), run in Unicorn, against the Mac build rounding to nearest with denormals flushed, bit for bit"""
import glob, os, re, struct, subprocess, sys
from concurrent.futures import ProcessPoolExecutor

S = os.path.dirname(os.path.abspath(__file__)); os.chdir(S)
sys.path.insert(0, S)
V = "../../tools/vitasdk/bin/arm-vita-eabi-"
VU1 = os.environ.get("VU1DIR", "../port/vu1")
F = "-O2 -fno-schedule-insns -DVU2C_JR_MISS(x)=(s->pad[2]=(x)|1) -DVU_HOST_KICK=ac_kick -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=softfp -mthumb -ffixed-r9 -fno-math-errno -fno-strict-aliasing -funsafe-math-optimizations -w".split() + ["-I" + VU1] + os.environ.get("ARMFLAGS", "").split()
RUNS = int(os.environ.get("RUNS", 16))
# the registers that a program leaves for the next ones (vuexit.py): the others may hold anything
import json
KEPT = set(json.load(open("auto/exit.json")))
SKIP = {4096 + r * 4 + i for r in range(32) for i in range(4) if "vf%d.%s" % (r, "xyzw"[i]) not in KEPT}


def one(name):
    from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, arm_const as A
    import a9run
    src = VU1 + "/auto/%s.c" % name; b = "%s/ac_%s" % (os.environ.get("TMPDIR", "/tmp"), name)
    entry = None
    for l in open(VU1 + "/table.h"):
        m = re.match(r'\s*\{"auto_(\w+)", \w+, 0x(\w+),', l)
        if m and m[1] == name: entry = {int(m[2], 16)} | (entry or set())
    subprocess.run([V + "gcc", *F, "-c", src, "-o", b + ".o"], check=True)
    precise = "VU_PRECISE" in open(src).read(200)
    open(b + ".k.c", "w").write('#include "vu_rt.h"\n#include "%s/autocheck.h"\nvoid ac_kick(vu_state* s, uint32_t* mem, uint32_t a) { s->kicks[s->nkick++ & 63] = Sm2PacketHash(mem, a); }\n' % S)
    subprocess.run([V + "gcc", *[f for f in F if "MISS" not in f], "-c", b + ".k.c", "-o", b + ".k.o"], check=True)
    r = subprocess.run([V + "gcc", "-nostdlib", "-Wl,-q,-Ttext=0x10000,-e,vu_auto_" + name, b + ".o", b + ".k.o", "-lgcc", "-o", b + ".elf"], capture_output=True, text=True)
    if r.returncode: return name, "link: " + r.stderr[:300]
    caps = "auto/%s.caps" % name
    open(b + ".m.c", "w").write(re.sub(r"(s->kicks\[s->nkick\+\+ & 63\] = )(\w+);", r"\1Sm2PacketHash(mem, \2);", open("auto/%s.c" % name).read()))
    subprocess.run(["clang", "-O1", "-w", "-I.", "-fno-math-errno", "-ffp-contract=off", "-include", "autocheck.h", "check.c", b + ".m.c", "-lm", "-o", b + ".x"], check=True)
    subprocess.run([b + ".x", caps], env=dict(os.environ, VU_FZ="1", VU_DUMP=b + ".dump", **({"VU_RTZ": "1"} if precise else {})), capture_output=True)
    want = open(b + ".dump", "rb").read(); D = 16384 + 512 + 64 + 8 + 256
    segs, start = a9run.load_elf(b + ".elf"); data = open(caps, "rb").read(); bad = []; n = 0
    for k in range(min(len(data) // a9run.CAP, RUNS)):
        c = data[k * a9run.CAP:(k + 1) * a9run.CAP]; addr, = struct.unpack_from("<I", c, 0)
        if addr not in entry: continue  # an entry with a hand version
        uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB); uc.ctl_set_cpu_model(A.UC_CPU_ARM_CORTEX_A9)
        uc.mem_map(a9run.CODE, 0x40000); uc.mem_map(a9run.STATE, 0x1000); uc.mem_map(a9run.MEM, 0x10000); uc.mem_map(a9run.STACK - 0x10000, 0x10000); uc.mem_map(a9run.RET, 0x1000)
        for a, blob, _ in segs: uc.mem_write(a, blob)
        st = bytearray(a9run.state_bytes(c)); st[632:636] = c[256 + 604:256 + 608]  # pad[1] = R
        uc.mem_write(a9run.STATE, bytes(st)); uc.mem_write(a9run.MEM, c[1568 + 16384:1568 + 32768])
        for r, v in ((A.UC_ARM_REG_C1_C0_2, uc.reg_read(A.UC_ARM_REG_C1_C0_2) | (0xF << 20)), (A.UC_ARM_REG_FPEXC, 0x40000000), (A.UC_ARM_REG_FPSCR, 1 << 24 | (3 << 22 if precise else 0)), (A.UC_ARM_REG_SP, a9run.STACK - 16), (A.UC_ARM_REG_R0, a9run.STATE), (A.UC_ARM_REG_R1, a9run.MEM), (A.UC_ARM_REG_R2, addr), (A.UC_ARM_REG_LR, a9run.RET | 1)): uc.reg_write(r, v)
        uc.emu_start(start | 1, a9run.RET, count=80_000_000); n += 1
        s = bytes(uc.mem_read(a9run.STATE, 900)); got = bytes(uc.mem_read(a9run.MEM, 16384)) + s[:512] + s[528:592] + s[624:628] + s[608:612] + s[640:896]
        w = want[k * D:(k + 1) * D]
        if got != w:
            g, h = struct.unpack("<%dI" % (D // 4), got), struct.unpack("<%dI" % (D // 4), w)
            d = [i for i in range(D // 4) if g[i] != h[i] and i not in SKIP]
            if not d: continue
            bad.append("run %d: %d words, first %s" % (k, len(d), ", ".join("%s %08x want %08x" % ("mem %x.%d" % (i // 4, i % 4) if i < 4096 else "vf%d.%d" % ((i - 4096) // 4, i % 4) if i < 4224 else "vi/kick/clip %d" % (i - 4224), g[i], h[i]) for i in d[:3])))
    for x in (".k.c", ".k.o", ".m.c", ".o", ".elf", ".x", ".dump"): os.path.exists(b + x) and os.unlink(b + x)
    return name, "%d/%d runs" % (n - len(bad), n) + (" | " + bad[0] if bad else "")


if __name__ == "__main__":
    names = sys.argv[2:] or [os.path.basename(p)[:-2] for p in sorted(glob.glob(VU1 + "/auto/*.c"))]
    with ProcessPoolExecutor(int(sys.argv[1]) if len(sys.argv) > 1 else 8) as ex: res = list(ex.map(one, names))
    good = [n for n, r in res if re.fullmatch(r"(\d+)/\1 runs", r)]
    print(len(good), "of", len(res), "programs identical")
    for n, r in res:
        if n not in good: print(n, r)
