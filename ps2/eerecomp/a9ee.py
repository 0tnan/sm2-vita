"""Run translated EE functions, built for the PS Vita CPU (Cortex-A9, Thumb-2,
VFP in round-toward-zero + flush-to-zero like Play!), in Unicorn on states
captured in Play! (SM2_EE_CAP): check the result against Play!'s and count
the ARM instructions really executed.

Usage: python -I a9ee.py <ee.elf> cap_F_k.in.gz [...]
Prints per capture: MIPS instructions (Play!), ARM instructions, ratio E,
result check; then the executed instruction mix and a Cortex-A9 cycle
estimate (the two cost models of ../vu/a9run.py).
"""
import array
import gzip
import os
import re
import struct
import sys
from collections import Counter

import capstone
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_HOOK_CODE
from unicorn import arm_const as A

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "vu"))
from a9run import classify, COST  # noqa: E402

RAM_SIZE, SPR_SIZE = 64 << 20, 16 << 10
RAMH, SPRH = 0x10000000, 0x14000000          # host copies of EE RAM and scratchpad
STATE, STACK_LO, STACK_HI, RET = 0x0E000000, 0x0E100000, 0x0F000000, 0x0FF00000
STATE_SIZE = 1524                             # ee_state (MIPSSTATE prefix up to VI[16])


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
    shentsize, shnum, _ = struct.unpack_from("<HHH", d, 46)
    secs = [struct.unpack_from("<10I", d, shoff + i * shentsize) for i in range(shnum)]
    syms = {}
    for s in secs:
        if s[1] != 2:  # SHT_SYMTAB
            continue
        strtab = secs[s[6]]
        for k in range(s[5] // 16):
            name, value, size, info, other, shndx = struct.unpack_from("<IIIBBH", d, s[4] + k * 16)
            n = d[strtab[4] + name:d.index(b"\0", strtab[4] + name)].decode()
            if n:
                syms[n] = value
    return segs, syms


def read_cap(path):
    d = gzip.open(path).read()
    h = struct.unpack_from("<8I", d, 0)
    ss = h[2]
    st = d[32:32 + ss]
    ram = d[32 + ss:32 + ss + RAM_SIZE]
    spr = d[32 + ss + RAM_SIZE:32 + ss + RAM_SIZE + SPR_SIZE]
    return h, st, ram, spr


def tab_bytes():
    t = array.array("I", bytes(4 << 20))
    for base in (0x00000000, 0x20000000, 0x30000000, 0x80000000):
        v = (RAMH - base) & 0xFFFFFFFF
        for p in range(RAM_SIZE >> 12):
            t[(base >> 12) + p] = v
    v = (SPRH - 0x70000000) & 0xFFFFFFFF
    for p in range(SPR_SIZE >> 12):
        t[(0x70000000 >> 12) + p] = v
    return t.tobytes()


def compare(st, stx, ram, ramx, spr, sprx):
    bad = []
    for r in range(1, 32):
        a, b = st[16 + 16 * r:32 + 16 * r], stx[16 + 16 * r:32 + 16 * r]
        if a != b:
            bad.append("r%d" % r)
    for name, off, n in (("hi/lo", 528, 32), ("sa", 560, 4), ("fpr", 704, 128), ("fpacc", 832, 4),
                         ("vf", 848 + 16, 496), ("vacc", 1376, 16), ("q", 1424, 4), ("vi", 1460, 64)):
        if st[off:off + n] != stx[off:off + n]:
            bad.append(name)
    if (struct.unpack_from("<I", st, 836)[0] ^ struct.unpack_from("<I", stx, 836)[0]) & 0x800000:
        bad.append("fcc")
    for name, a, b in (("ram", ram, ramx), ("spr", spr, sprx)):
        if a != b:
            wa = array.array("I", a)
            wb = array.array("I", b)
            n = sum(1 for x, y in zip(wa, wb) if x != y)
            bad.append("%d %s words" % (n, name))
    return bad


def main():
    elf = sys.argv[1]
    caps = sys.argv[2:]
    segs, syms = load_elf(elf)
    lo = min(v for v, _, _ in segs) & ~0xFFF
    hi = (max(v + m for v, _, m in segs) + 0xFFF) & ~0xFFF
    tab = tab_bytes()
    direct = array.array("I", [syms["ee_other"]]) * (((0x005A1E50 - 0x00100000 + 0x7FFF) & ~0x7FFF) // 4 + 1)
    for n, v in syms.items():
        if n.startswith("f_") and len(n) == 10:
            direct[(int(n[2:], 16) - 0x00100000) // 4] = v  # Thumb bit already set
    direct = direct.tobytes()
    # what ee_table.c, next to the ELF (or in $EE_GEN), says of each function
    table = os.path.join(os.environ.get("EE_GEN") or os.path.dirname(elf), "ee_table.c")
    kinds = {int(m[1], 16): int(m[2]) for m in re.finditer(r"\{0x(\w+)u, \(ee_fn\)f_\w+, 0x00000000u, (\d+)\}", open(table).read())}
    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_THUMB)
    code = {v: b for v, b, _ in segs}
    per_addr = Counter()
    tot_arm = tot_mips = 0
    ok = 0
    for path in caps:
        h, st, ram, spr = read_cap(path)
        out = path.replace(".in.gz", ".out.gz")
        hx, stx, ramx, sprx = read_cap(out)
        mips = hx[4] | hx[5] << 32
        uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.ctl_set_cpu_model(A.UC_CPU_ARM_CORTEX_A9)
        uc.mem_map(lo, hi - lo)
        for v, b, _ in segs:
            uc.mem_write(v, b)
        tab_at = syms.get("a9_mem", syms["ee_tab"])
        st_at = syms["a9_mem"] + (4 << 20) if "a9_mem" in syms else STATE
        uc.mem_write(tab_at, tab)
        uc.mem_write(syms["ee_dir"], direct)
        if "a9_kind" in syms:
            uc.mem_write(syms["a9_kind"], struct.pack("<I", kinds.get(h[1], 0)))
        uc.mem_map(RAMH, RAM_SIZE)
        uc.mem_write(RAMH, ram)
        uc.mem_map(SPRH, SPR_SIZE)
        uc.mem_write(SPRH, spr)
        uc.mem_map(STATE, 0x1000)
        s = bytearray(st[:STATE_SIZE])
        struct.pack_into("<i", s, 12, 0x3FFFFFFF)  # quota: never stop
        uc.mem_write(st_at, bytes(s))
        uc.mem_map(STACK_LO, STACK_HI - STACK_LO)
        uc.mem_map(RET, 0x1000)
        uc.reg_write(A.UC_ARM_REG_C1_C0_2, uc.reg_read(A.UC_ARM_REG_C1_C0_2) | (0xF << 20))
        uc.reg_write(A.UC_ARM_REG_FPEXC, 0x40000000)
        uc.reg_write(A.UC_ARM_REG_FPSCR, (3 << 22) | (1 << 24))  # round toward zero, flush to zero (Play!)
        uc.reg_write(A.UC_ARM_REG_SP, STACK_HI - 64)
        uc.reg_write(A.UC_ARM_REG_R0, st_at)
        uc.reg_write(A.UC_ARM_REG_R1, h[1])
        uc.reg_write(A.UC_ARM_REG_LR, RET | 1)
        counts = Counter()

        def hook(uc_, address, size, user):
            counts[address] += 1

        uc.hook_add(UC_HOOK_CODE, hook, begin=lo, end=hi)
        uc.emu_start(syms["a9_run"] | 1, RET, count=200_000_000)
        n_arm = sum(counts.values())
        per_addr.update(counts)
        st2 = bytes(uc.mem_read(st_at, STATE_SIZE))
        ram2 = bytes(uc.mem_read(RAMH, RAM_SIZE))
        spr2 = bytes(uc.mem_read(SPRH, SPR_SIZE))
        hw, left, left_at, badr, bails = (struct.unpack("<I", uc.mem_read(syms[n], 4))[0]
                                          for n in ("a9_hw", "a9_left", "a9_left_at", "a9_bad", "a9_bails"))
        ret = struct.unpack_from("<I", st, 16 + 31 * 16)[0]
        pc = struct.unpack_from("<I", st2, 0)[0]
        bad = compare(st2, stx[:STATE_SIZE], ram2, ramx, spr2, sprx)
        if pc != ret:
            bad.insert(0, "returned to %08X" % pc)
        note = ""
        if hw or left or badr or bails:
            note = " (hardware %d, left native %d at %08X, bad resume %d, bails %d)" % (hw, left, left_at, badr, bails)
        good = not bad
        ok += good
        tot_arm += n_arm
        tot_mips += mips
        print("%s: MIPS %6d  ARM %7d  E %.2f  %s%s" % (os.path.basename(path), mips, n_arm, n_arm / max(mips, 1),
                                                     "ok" if good else "DIFF " + ", ".join(bad), note))
    print("\n%d/%d captures give Play!'s results" % (ok, len(caps)))
    print("ARM instructions per MIPS instruction (E): %.2f (%d ARM / %d MIPS)" % (tot_arm / tot_mips, tot_arm, tot_mips))
    mix = Counter()
    names = Counter()
    for a, n in per_addr.items():
        for v, b in code.items():
            if v <= a < v + len(b):
                insn = next(md.disasm(b[a - v:a - v + 4], a, count=1), None)
                if insn is None:
                    mix["?"] += n
                else:
                    mix[classify(insn)] += n
                    names[insn.mnemonic] += n
    tot = sum(mix.values())
    clo = sum(v * COST[k][0] for k, v in mix.items())
    chi = sum(v * COST[k][1] for k, v in mix.items())
    print("executed mix:")
    for k, v in mix.most_common():
        print("  %-18s %5.1f %%" % (k, 100.0 * v / tot))
    print("top mnemonics:", ", ".join("%s %.1f%%" % (k, 100.0 * v / tot) for k, v in names.most_common(16)))
    print("Cortex-A9 cycles per MIPS instruction: %.2f (optimistic) to %.2f (pessimistic)" % (clo / tot_mips, chi / tot_mips))
    for mf in (1.17e6,):
        print("  at %.2f M EE instructions per frame, 30 fps: %.0f%% to %.0f%% of one 444 MHz core" % (
            mf / 1e6, 100 * clo / tot_mips * mf * 30 / 444e6, 100 * chi / tot_mips * mf * 30 / 444e6))
    if os.environ.get("A9_FUNCS"):
        # ARM instructions executed per translated function (symbol ranges)
        fs = sorted((v & ~1, n) for n, v in syms.items() if n.startswith("f_") or n in ("ee_call", "ee_jump", "memcpy", "memset"))
        import bisect
        starts = [a for a, _ in fs]
        per_f = Counter()
        for a, n in per_addr.items():
            k = bisect.bisect_right(starts, a) - 1
            per_f[fs[k][1] if k >= 0 else "?"] += n
        with open(os.environ["A9_FUNCS"], "w") as f:
            for n, c in per_f.most_common():
                f.write("%s %d\n" % (n, c))
    if os.environ.get("A9_ANNOT"):
        with open(os.environ["A9_ANNOT"], "w") as f:
            for a in sorted(per_addr):
                for v, b in code.items():
                    if v <= a < v + len(b):
                        insn = next(md.disasm(b[a - v:a - v + 4], a, count=1), None)
                        if insn:
                            f.write("%9d  %08x  %-8s %s\n" % (per_addr[a], a, insn.mnemonic, insn.op_str))


if __name__ == "__main__":
    main()
