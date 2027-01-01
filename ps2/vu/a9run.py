"""Run a translated VU1 program, built for the PS Vita CPU (Cortex-A9, Thumb-2,
NEON), in Unicorn on captured Play! states: check the results and count the
ARM instructions really executed.

Usage: python -I a9run.py <prog.elf> <vu1cap.bin> [max_runs]
Prints per run: VU pairs (Play!), ARM instructions, ratio, result check; then
the executed instruction mix and a Cortex-A9 cycle estimate (two cost models).
"""
import struct
import os
import sys
from collections import Counter

import capstone
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn import arm_const as A

CAP = 50720
CODE, STATE, MEM, STACK, RET = 0x10000, 0x200000, 0x300000, 0x400000, 0x0FF00000


def load_elf(path):
    d = open(path, "rb").read()
    phoff, = struct.unpack_from("<I", d, 28)
    phentsize, phnum = struct.unpack_from("<HH", d, 42)
    segs = []
    for i in range(phnum):
        ptype, off, vaddr, _, filesz, memsz, _, _ = struct.unpack_from("<8I", d, phoff + i * phentsize)
        if ptype == 1:
            segs.append((vaddr, d[off:off + filesz], memsz))
    shoff, = struct.unpack_from("<I", d, 32)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", d, 46)
    entry, = struct.unpack_from("<I", d, 24)
    return segs, entry


def state_bytes(c):
    regs = c[256:256 + 656]
    vf, acc = regs[0:512], regs[512:528]
    vi = struct.unpack_from("<16I", regs, 528)
    q, i, p, r, clip, mac, status, top, itop = struct.unpack_from("<9I", regs, 592)
    out = bytearray(vf + acc)
    out += struct.pack("<16i", *[((v & 0xFFFF) ^ 0x8000) - 0x8000 for v in vi])
    out += struct.pack("<3I", q, i, p)
    out += struct.pack("<5I", mac, clip, status, top, itop)
    out += struct.pack("<4I", 0, 0, 0, 0)  # nkick, pad
    out += bytes(256)  # kicks
    return bytes(out)


def close_word(a, b):
    if a == b:
        return 2
    d = (a - b) & 0xFFFFFFFF
    if d <= 2 or d >= 0xFFFFFFFE:
        return 1
    if not (a >> 23) & 0xFF or not (b >> 23) & 0xFF:
        return 0  # integers (FTOI results) look like denormals: integer rule only
    fa, fb = struct.unpack("<ff", struct.pack("<II", a, b))
    if fa == fa and fb == fb and abs(fa) < 3e38 and abs(fb) < 3e38 and abs(fa - fb) <= 1e-4 * max(abs(fa), abs(fb)):
        return 1
    return 0


def classify(insn):
    m, ops = insn.mnemonic, insn.op_str
    if m.startswith(("vld", "vst", "vpush", "vpop")):
        return "neon load/store"
    if m.startswith("vmov") and ("r" in ops.split(",")[0] or any(t.strip().startswith("r") for t in ops.split(","))):
        regs = [t.strip() for t in ops.split(",")]
        if regs[0].startswith(("r", "ip", "lr", "sb", "sl", "fp")):
            return "neon->core move"
        return "core->neon move"
    if m.startswith(("vdiv", "vsqrt")):
        return "vfp div/sqrt"
    if m.startswith("vmrs") or m.startswith("vmsr"):
        return "neon->core move"
    if m.startswith("v"):
        if "q" in ops.replace("eq", ""):
            return "neon quad op"
        if "d" in ops:
            return "neon double op"
        return "vfp scalar op"
    if m.startswith(("ldr", "str", "ldm", "stm", "push", "pop")):
        return "core load/store"
    if m.startswith(("b", "cb", "tb")) and m not in ("bic", "bics", "bfi", "bfc"):
        return "branch"
    if m.startswith("it"):
        return "it"
    return "core alu"


# issue cycles per class: (optimistic, pessimistic). Cortex-A9 NEON MPE has a
# 64-bit datapath: quad float ops issue in 2 cycles; NEON->core moves stall the
# integer pipeline until the NEON result is ready.
COST = {
    "core alu": (0.5, 1.0), "core load/store": (1.0, 1.0), "branch": (1.0, 1.0), "it": (0.0, 0.5),
    "neon quad op": (1.0, 2.0), "neon double op": (1.0, 1.0), "vfp scalar op": (1.0, 1.0),
    "neon load/store": (1.0, 2.0), "core->neon move": (1.0, 1.0), "neon->core move": (3.0, 20.0),
    "vfp div/sqrt": (10.0, 15.0), "?": (1.0, 1.0),
}


def main():
    elf, capfile = sys.argv[1:3]
    maxruns = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
    segs, entry = load_elf(elf)
    data = open(capfile, "rb").read()
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    code_bytes = {}
    for vaddr, blob, memsz in segs:
        code_bytes[vaddr] = blob

    per_addr = Counter()
    tot_arm = tot_pairs = 0
    ok_runs = runs = 0
    words = Counter()
    for k in range(min(len(data) // CAP, maxruns)):
        c = data[k * CAP:(k + 1) * CAP]
        addr, nkick, vucycles, _ = struct.unpack_from("<4I", c, 0)
        if os.environ.get("A9_PER_RUN"):  # captures without the count: thousands of cycles per run
            vucycles = 1000
        uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(A.UC_CPU_ARM_CORTEX_A9)
        uc.mem_map(CODE, 0x20000)
        for vaddr, blob, memsz in segs:
            uc.mem_write(vaddr, blob)
        uc.mem_map(STATE, 0x1000)
        uc.mem_map(MEM, 0x10000)
        uc.mem_map(STACK - 0x10000, 0x10000)
        uc.mem_map(RET, 0x1000)
        uc.mem_write(STATE, state_bytes(c))
        uc.mem_write(MEM, c[1568 + 16384:1568 + 32768])
        uc.reg_write(A.UC_ARM_REG_C1_C0_2, uc.reg_read(A.UC_ARM_REG_C1_C0_2) | (0xF << 20))
        uc.reg_write(A.UC_ARM_REG_FPEXC, 0x40000000)
        uc.reg_write(A.UC_ARM_REG_FPSCR, 1 << 24)  # flush to zero, like the VU
        uc.reg_write(A.UC_ARM_REG_SP, STACK - 16)
        uc.reg_write(A.UC_ARM_REG_R0, STATE)
        uc.reg_write(A.UC_ARM_REG_R1, MEM)
        uc.reg_write(A.UC_ARM_REG_R2, addr)
        uc.reg_write(A.UC_ARM_REG_LR, RET | 1)
        counts = Counter()

        def hook(uc_, address, size, user):
            counts[address] += 1

        uc.hook_add(UC_HOOK_CODE, hook, begin=CODE, end=CODE + 0x20000)
        uc.emu_start(entry | 1, RET, count=50_000_000)
        n_arm = sum(counts.values())
        per_addr.update(counts)
        mem = uc.mem_read(MEM, 16384)
        want = c[1568 + 32768:1568 + 49152]
        got_w = struct.unpack("<4096I", mem)
        want_w = struct.unpack("<4096I", want)
        r = Counter(close_word(a, b) for a, b in zip(got_w, want_w))
        words.update(r)
        if os.environ.get("A9_BAD"):
            for i, (a, b) in enumerate(zip(got_w, want_w)):
                if close_word(a, b) == 0:
                    print("  run %d bad word %d.%d got %08x want %08x" % (k + 1, i // 4, i % 4, a, b))
        st = uc.mem_read(STATE, 896)
        if os.environ.get("A9_DUMP"):  # output memory + VU state (VI, CLIP, kicks) of each run, appended
            with open(os.environ["A9_DUMP"], "ab") as f:
                f.write(bytes(mem) + bytes(st[512:896]))
        nk, = struct.unpack_from("<I", st, 624)
        # Play! records at most 60 kicks (count stays 60); the state keeps the last 64
        kst = struct.unpack_from("<64I", st, 640)
        kcap = struct.unpack_from("<60I", c, 16)
        kicks_ok = (nk == nkick) if nkick < 60 else (nk >= 60)
        kicks_ok = kicks_ok and all((kst[i & 63] & 0x3FF) == (kcap[i] & 0x3FF)
                                    for i in range(max(0, nk - 64), min(nkick, 60)))
        pairs = vucycles // 2
        runs += 1
        good = r[0] == 0 and kicks_ok
        ok_runs += good
        tot_arm += n_arm
        tot_pairs += pairs
        print("run %2d: VU pairs %5d  ARM insns %6d  (%.1f per pair)  %s" % (
            k + 1, pairs, n_arm, n_arm / max(pairs, 1), "ok" if good else "DIFF (%d words)" % r[0]))

    print("\n%d/%d runs give Play!'s results (memory words exact %d, rounding %d, wrong %d)" % (
        ok_runs, runs, words[2], words[1], words[0]))
    print("ARM instructions per VU instruction pair: %.2f (%d ARM / %d pairs)" % (
        tot_arm / tot_pairs, tot_arm, tot_pairs))
    mix = Counter()
    names = Counter()
    for a, n in per_addr.items():
        for vaddr, blob in code_bytes.items():
            if vaddr <= a < vaddr + len(blob):
                insn = next(md.disasm(blob[a - vaddr:a - vaddr + 4], a, count=1), None)
                if insn is None:
                    mix["?"] += n
                else:
                    mix[classify(insn)] += n
                    names[insn.mnemonic] += n
    if os.environ.get("A9_ANNOT"):
        with open(os.environ["A9_ANNOT"], "w") as f:
            for vaddr, blob in code_bytes.items():
                md.skipdata = True  # literal pools and padding: keep going
                for insn in md.disasm(blob, vaddr):
                    f.write("%9d  %05x  %-8s %s\n" % (per_addr.get(insn.address, 0), insn.address, insn.mnemonic, insn.op_str))
    tot = sum(mix.values())
    lo = sum(v * COST[k][0] for k, v in mix.items())
    hi = sum(v * COST[k][1] for k, v in mix.items())
    print("executed mix:")
    for k, v in mix.most_common():
        print("  %-18s %5.1f %%" % (k, 100.0 * v / tot))
    print("top mnemonics:", ", ".join("%s %.1f%%" % (k, 100.0 * v / tot) for k, v in names.most_common(14)))
    print("Cortex-A9 cycles per VU pair: %.1f (optimistic) to %.1f (pessimistic)" % (lo / tot_pairs, hi / tot_pairs))
    for pairs_frame in (1.7e6, 2.0e6):
        print("  at %.1f M VU1 pairs per frame, 30 fps: %.0f%% to %.0f%% of one 444 MHz core" % (
            pairs_frame / 1e6, 100 * lo / tot_pairs * pairs_frame / 14.8e6, 100 * hi / tot_pairs * pairs_frame / 14.8e6))


if __name__ == "__main__":
    main()
