"""EE work per game frame from two sm2probe block-count dumps.

Usage: python -I ee_profile.py <elf> <a.bin> <b.bin> <frames> [top]
Each dump holds {u32 index, u32 size, u64 count}, index = (start & 0x1FFFFFF) >> 2.
Prints the executed EE instructions per frame, the hottest blocks with their
code, and the instructions spent in busy-wait loops: blocks that branch back
to themselves (or a 2-block cycle) and only load, compare and branch.
"""
import struct, sys
from collections import defaultdict
import capstone
import os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ee_stats import classify  # noqa: E402

def load_dump(path):
    d = open(path, "rb").read()
    out = {}
    for i in range(0, len(d), 16):
        idx, size, cnt = struct.unpack_from("<IIQ", d, i)
        out[idx] = (size, cnt)
    return out

def load_elf(path):
    d = open(path, "rb").read()
    phoff, = struct.unpack_from("<I", d, 28)
    phnum, = struct.unpack_from("<H", d, 44)
    segs = []
    for i in range(phnum):
        p = struct.unpack_from("<8I", d, phoff + i * 32)
        if p[0] == 1:
            segs.append((p[2], d[p[1]:p[1] + p[4]]))
    return segs

def word_at(segs, addr):
    for base, data in segs:
        if base <= addr < base + len(data) - 3:
            return struct.unpack_from("<I", data, addr - base)[0]
    return None

md = capstone.Cs(capstone.CS_ARCH_MIPS, capstone.CS_MODE_MIPS64 | capstone.CS_MODE_LITTLE_ENDIAN)

def disasm(segs, addr, n):
    lines = []
    for k in range(n):
        a = addr + 4 * k
        w = word_at(segs, a)
        if w is None:
            lines.append((a, "??", ""))
            continue
        ins = list(md.disasm(struct.pack("<I", w), a))
        lines.append((a, ins[0].mnemonic, ins[0].op_str) if ins else (a, ".word", "0x%08x" % w))
    return lines

LOADS = {"lw", "lb", "lbu", "lh", "lhu", "ld", "lwu", "lq"}
BRANCH = {"beq", "bne", "beqz", "bnez", "bgez", "bltz", "bgtz", "blez", "beql", "bnel", "b", "beqzl", "bnezl"}
PURE = LOADS | {"andi", "and", "ori", "or", "slt", "sltu", "slti", "sltiu", "lui", "nop", "move", "addiu", "daddu", "sll", "srl", "xori", "sync", "sync.p", "mfc0"} | BRANCH

def branch_target(mn, ops, a):
    if mn in BRANCH:
        t = ops.split(",")[-1].strip()
        try:
            return int(t, 16)
        except ValueError:
            return None
    return None

def main():
    elf, a_bin, b_bin, frames = sys.argv[1:5]
    top = int(sys.argv[5]) if len(sys.argv) > 5 else 25
    frames = float(frames)
    segs = load_elf(elf)
    a, b = load_dump(a_bin), load_dump(b_bin)
    dyn = {}
    for idx, (size, cnt) in b.items():
        c = cnt - a.get(idx, (0, 0))[1]
        if c > 0:
            dyn[idx] = (size, c)
    total = sum(s * c for s, c in dyn.values())
    print("EE instructions per frame (all blocks): %.2f M over %d frames" % (total / frames / 1e6, frames))
    # busy-wait detection
    spin = {}
    for idx, (size, c) in dyn.items():
        addr = idx << 2
        if addr < 0x100000:
            continue
        code = disasm(segs, addr, size)
        mns = [m for _, m, _ in code]
        targets = [branch_target(m, o, x) for x, m, o in code]
        loops_self = addr in targets
        stores = any(m.startswith("s") and m not in ("sll", "srl", "sra", "slt", "sltu", "slti", "sltiu", "sync", "sync.p", "subu", "sllv", "srlv", "dsll", "dsrl", "dsll32", "dsrl32") for m in mns)
        calls = any(m in ("jal", "jalr", "syscall") for m in mns)
        if loops_self and not stores and not calls and all(m in PURE for m in mns):
            spin[idx] = size * c
    spin_total = sum(spin.values())
    print("busy-wait loops (self-loops that only load/compare): %.2f M per frame (%.1f %%), %d loops"
          % (spin_total / frames / 1e6, 100.0 * spin_total / total, len(spin)))
    work = total - spin_total
    print("EE work per frame (spin excluded): %.2f M" % (work / frames / 1e6))
    mix = defaultdict(int)
    for idx, (size, c) in dyn.items():
        if idx in spin:
            continue
        for k in range(size):
            w = word_at(segs, (idx << 2) + 4 * k)
            mix[classify(w)[0] if w is not None else "outside-elf"] += c
    print("executed mix (spin excluded): " + ", ".join("%s %.1f %%" % (g, 100.0 * v / work)
                                                     for g, v in sorted(mix.items(), key=lambda kv: -kv[1])))
    print("\nhottest blocks (instructions per frame, share, executions per frame):")
    for idx, (size, c) in sorted(dyn.items(), key=lambda kv: -kv[1][0] * kv[1][1])[:top]:
        addr = idx << 2
        tag = "SPIN" if idx in spin else ""
        print("  %08X  size %3d  %10.0f/frame  %5.1f %%  x%.0f  %s" % (addr, size, size * c / frames, 100.0 * size * c / total, c / frames, tag))
        if tag or size <= 8:
            for x, m, o in disasm(segs, addr, min(size, 8)):
                print("        %08X  %-8s %s" % (x, m, o))
    # function-ish grouping: by 4 KB page to show where time goes
    pages = defaultdict(int)
    for idx, (size, c) in dyn.items():
        if idx not in spin:
            pages[(idx << 2) & ~0xFFF] += size * c
    print("\nwork by 4 KB code page (top 15):")
    for p, v in sorted(pages.items(), key=lambda kv: -kv[1])[:15]:
        print("  %08X  %6.2f %%" % (p, 100.0 * v / work))

main()
