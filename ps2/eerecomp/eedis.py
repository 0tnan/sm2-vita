"""Decoder and disassembler for the PS2 Emotion Engine (MIPS R5900).

decode(word, pc) -> Insn with the mnemonic and its fields. Covers the MIPS III
subset the EE implements, the R5900 additions (3-operand mult, pipeline 1
mult/div, MMI 128-bit integer SIMD, lq/sq), the single-precision FPU with its
accumulator, and COP2 (VU0 macro mode). Encodings follow Play!'s tables
(MA_EE.cpp, MA_MIPSIV.cpp, COP_FPU.cpp, COP_VU.cpp).

Usage: python3 -I eedis.py <elf> [start_hex [count]]   (disassembly)
       python3 -I eedis.py <elf> --census               (mnemonic counts)
"""
import struct
import sys

GPR = ["zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
       "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"]

SPECIAL = {0x00: "sll", 0x02: "srl", 0x03: "sra", 0x04: "sllv", 0x06: "srlv", 0x07: "srav",
           0x08: "jr", 0x09: "jalr", 0x0A: "movz", 0x0B: "movn", 0x0C: "syscall", 0x0D: "break",
           0x0F: "sync", 0x10: "mfhi", 0x11: "mthi", 0x12: "mflo", 0x13: "mtlo", 0x14: "dsllv",
           0x16: "dsrlv", 0x17: "dsrav", 0x18: "mult", 0x19: "multu", 0x1A: "div", 0x1B: "divu",
           0x20: "add", 0x21: "addu", 0x22: "sub", 0x23: "subu", 0x24: "and", 0x25: "or",
           0x26: "xor", 0x27: "nor", 0x28: "mfsa", 0x29: "mtsa", 0x2A: "slt", 0x2B: "sltu",
           0x2C: "dadd", 0x2D: "daddu", 0x2E: "dsub", 0x2F: "dsubu", 0x30: "tge", 0x31: "tgeu",
           0x32: "tlt", 0x33: "tltu", 0x34: "teq", 0x36: "tne", 0x38: "dsll", 0x3A: "dsrl",
           0x3B: "dsra", 0x3C: "dsll32", 0x3E: "dsrl32", 0x3F: "dsra32"}
REGIMM = {0x00: "bltz", 0x01: "bgez", 0x02: "bltzl", 0x03: "bgezl", 0x08: "tgei", 0x09: "tgeiu",
          0x0A: "tlti", 0x0B: "tltiu", 0x0C: "teqi", 0x0E: "tnei", 0x10: "bltzal", 0x11: "bgezal",
          0x12: "bltzall", 0x13: "bgezall", 0x18: "mtsab", 0x19: "mtsah"}
OPCODE = {0x02: "j", 0x03: "jal", 0x04: "beq", 0x05: "bne", 0x06: "blez", 0x07: "bgtz",
          0x08: "addi", 0x09: "addiu", 0x0A: "slti", 0x0B: "sltiu", 0x0C: "andi", 0x0D: "ori",
          0x0E: "xori", 0x0F: "lui", 0x14: "beql", 0x15: "bnel", 0x16: "blezl", 0x17: "bgtzl",
          0x18: "daddi", 0x19: "daddiu", 0x1A: "ldl", 0x1B: "ldr", 0x1E: "lq", 0x1F: "sq",
          0x20: "lb", 0x21: "lh", 0x22: "lwl", 0x23: "lw", 0x24: "lbu", 0x25: "lhu", 0x26: "lwr",
          0x27: "lwu", 0x28: "sb", 0x29: "sh", 0x2A: "swl", 0x2B: "sw", 0x2C: "sdl", 0x2D: "sdr",
          0x2E: "swr", 0x2F: "cache", 0x31: "lwc1", 0x33: "pref", 0x36: "lqc2", 0x37: "ld",
          0x39: "swc1", 0x3E: "sqc2", 0x3F: "sd"}
MMI = {0x00: "madd", 0x01: "maddu", 0x04: "plzcw", 0x10: "mfhi1", 0x11: "mthi1", 0x12: "mflo1",
       0x13: "mtlo1", 0x18: "mult1", 0x19: "multu1", 0x1A: "div1", 0x1B: "divu1", 0x20: "madd1",
       0x21: "maddu1", 0x30: "pmfhl", 0x31: "pmthl", 0x34: "psllh", 0x36: "psrlh", 0x37: "psrah",
       0x3C: "psllw", 0x3E: "psrlw", 0x3F: "psraw"}
MMI0 = {0x00: "paddw", 0x01: "psubw", 0x02: "pcgtw", 0x03: "pmaxw", 0x04: "paddh", 0x05: "psubh",
        0x06: "pcgth", 0x07: "pmaxh", 0x08: "paddb", 0x09: "psubb", 0x0A: "pcgtb", 0x10: "paddsw",
        0x11: "psubsw", 0x12: "pextlw", 0x13: "ppacw", 0x14: "paddsh", 0x15: "psubsh",
        0x16: "pextlh", 0x17: "ppach", 0x18: "paddsb", 0x19: "psubsb", 0x1A: "pextlb",
        0x1B: "ppacb", 0x1E: "pext5", 0x1F: "ppac5"}
MMI1 = {0x01: "pabsw", 0x02: "pceqw", 0x03: "pminw", 0x04: "padsbh", 0x05: "pabsh", 0x06: "pceqh",
        0x07: "pminh", 0x0A: "pceqb", 0x10: "padduw", 0x11: "psubuw", 0x12: "pextuw",
        0x14: "padduh", 0x15: "psubuh", 0x16: "pextuh", 0x18: "paddub", 0x19: "psubub",
        0x1A: "pextub", 0x1B: "qfsrv"}
MMI2 = {0x00: "pmaddw", 0x02: "psllvw", 0x03: "psrlvw", 0x04: "pmsubw", 0x08: "pmfhi", 0x09: "pmflo",
        0x0A: "pinth", 0x0C: "pmultw", 0x0D: "pdivw", 0x0E: "pcpyld", 0x10: "pmaddh",
        0x11: "phmadh", 0x12: "pand", 0x13: "pxor", 0x14: "pmsubh", 0x15: "phmsbh",
        0x1A: "pexeh", 0x1B: "prevh", 0x1C: "pmulth", 0x1D: "pdivbw", 0x1E: "pexew", 0x1F: "prot3w"}
MMI3 = {0x00: "pmadduw", 0x03: "psravw", 0x08: "pmthi", 0x09: "pmtlo", 0x0A: "pinteh",
        0x0C: "pmultuw", 0x0D: "pdivuw", 0x0E: "pcpyud", 0x12: "por", 0x13: "pnor", 0x1A: "pexch",
        0x1B: "pcpyh", 0x1E: "pexcw"}
FPU_S = {0x00: "add.s", 0x01: "sub.s", 0x02: "mul.s", 0x03: "div.s", 0x04: "sqrt.s", 0x05: "abs.s",
         0x06: "mov.s", 0x07: "neg.s", 0x16: "rsqrt.s", 0x18: "adda.s", 0x19: "suba.s",
         0x1A: "mula.s", 0x1C: "madd.s", 0x1D: "msub.s", 0x1E: "madda.s", 0x1F: "msuba.s",
         0x24: "cvt.w.s", 0x28: "max.s", 0x29: "min.s", 0x30: "c.f.s", 0x32: "c.eq.s",
         0x34: "c.lt.s", 0x36: "c.le.s"}
COP0_C0 = {0x01: "tlbr", 0x02: "tlbwi", 0x06: "tlbwr", 0x08: "tlbp", 0x18: "eret", 0x38: "ei", 0x39: "di"}
# COP2 macro mode (VU0): main table by funct, then 4 tables by (fd field) for funct 0x3C..0x3F
VEC = {}
for i, n in enumerate(["vaddbc", "vsubbc", "vmaddbc", "vmsubbc", "vmaxbc", "vminibc", "vmulbc"]):
    for bc in range(4):
        VEC[i * 4 + bc] = n
VEC.update({0x1C: "vmulq", 0x1D: "vmaxi", 0x1E: "vmuli", 0x1F: "vminii", 0x20: "vaddq",
            0x21: "vmaddq", 0x22: "vaddi", 0x23: "vmaddi", 0x24: "vsubq", 0x25: "vmsubq",
            0x26: "vsubi", 0x27: "vmsubi", 0x28: "vadd", 0x29: "vmadd", 0x2A: "vmul", 0x2B: "vmax",
            0x2C: "vsub", 0x2D: "vmsub", 0x2E: "vopmsub", 0x2F: "vmini", 0x30: "viadd",
            0x31: "visub", 0x32: "viaddi", 0x34: "viand", 0x35: "vior", 0x38: "vcallms",
            0x39: "vcallmsr"})
VX = [
    {4: "vitof0", 5: "vftoi0", 7: "vmulaq", 8: "vaddaq", 10: "vadda", 11: "vsuba", 12: "vmove",
     13: "vlqi", 14: "vdiv", 15: "vmtir", 16: "vrnext"},
    {4: "vitof4", 5: "vftoi4", 7: "vabs", 8: "vmaddaq", 9: "vmsubaq", 10: "vmadda", 11: "vmsuba",
     12: "vmr32", 13: "vsqi", 14: "vsqrt", 15: "vmfir", 16: "vrget"},
    {4: "vitof12", 5: "vftoi12", 7: "vmulai", 8: "vaddai", 9: "vsubai", 10: "vmula", 11: "vopmula",
     13: "vlqd", 14: "vrsqrt", 15: "vilwr", 16: "vrinit"},
    {4: "vitof15", 5: "vftoi15", 7: "vclip", 8: "vmaddai", 9: "vmsubai", 11: "vnop", 13: "vsqd",
     14: "vwaitq", 15: "viswr", 16: "vrxor"},
]
for t in VX:
    t.update({0: "vaddabc", 1: "vsubabc", 2: "vmaddabc", 3: "vmsubabc", 6: "vmulabc"})

BRANCH = {"beq", "bne", "blez", "bgtz", "bltz", "bgez", "bltzal", "bgezal", "bc1f", "bc1t",
          "bc0f", "bc0t", "bc2f", "bc2t"}
BRANCH_LIKELY = {"beql", "bnel", "blezl", "bgtzl", "bltzl", "bgezl", "bltzall", "bgezall",
                 "bc1fl", "bc1tl", "bc0fl", "bc0tl", "bc2fl", "bc2tl"}
JUMPS = {"j", "jal", "jr", "jalr"}


class Insn:
    __slots__ = ("pc", "word", "op", "rs", "rt", "rd", "sa", "imm", "uimm", "target", "fs", "ft",
                 "fd", "funct", "dest", "bc")

    def __init__(self, pc, word):
        self.pc = pc
        self.word = word
        self.rs = (word >> 21) & 31
        self.rt = (word >> 16) & 31
        self.rd = (word >> 11) & 31
        self.sa = (word >> 6) & 31
        self.uimm = word & 0xFFFF
        self.imm = self.uimm - 0x10000 if self.uimm & 0x8000 else self.uimm
        self.funct = word & 63
        self.target = None
        # FPU / COP2 field names (same bit positions as rt/rd/sa)
        self.ft = self.rt
        self.fs = self.rd
        self.fd = self.sa
        self.dest = (word >> 21) & 15
        self.bc = word & 3
        self.op = None

    @property
    def is_branch(self):
        return self.op in BRANCH or self.op in BRANCH_LIKELY

    @property
    def likely(self):
        return self.op in BRANCH_LIKELY

    @property
    def has_delay(self):
        return self.is_branch or self.op in JUMPS

    def __repr__(self):
        return "%08X  %08X  %s" % (self.pc, self.word, disasm(self))


def decode(word, pc=0):
    i = Insn(pc, word)
    op = word >> 26
    if op == 0x00:
        i.op = SPECIAL.get(i.funct)
        if word == 0:
            i.op = "nop"
    elif op == 0x01:
        i.op = REGIMM.get(i.rt)
    elif op == 0x10:
        if i.rs == 0:
            i.op = "mfc0"
        elif i.rs == 4:
            i.op = "mtc0"
        elif i.rs == 8:
            i.op = {0: "bc0f", 1: "bc0t", 2: "bc0fl", 3: "bc0tl"}.get(i.rt)
        elif i.rs == 0x10:
            i.op = COP0_C0.get(i.funct)
    elif op == 0x11:
        if i.rs == 0:
            i.op = "mfc1"
        elif i.rs == 2:
            i.op = "cfc1"
        elif i.rs == 4:
            i.op = "mtc1"
        elif i.rs == 6:
            i.op = "ctc1"
        elif i.rs == 8:
            i.op = {0: "bc1f", 1: "bc1t", 2: "bc1fl", 3: "bc1tl"}.get(i.rt)
        elif i.rs == 0x10:
            i.op = FPU_S.get(i.funct)
        elif i.rs == 0x14 and i.funct == 0x20:
            i.op = "cvt.s.w"
    elif op == 0x12:
        if i.rs & 0x10:
            if i.funct >= 0x3C:
                i.op = VX[i.funct - 0x3C].get(i.sa)
            else:
                i.op = VEC.get(i.funct)
        else:
            i.op = {1: "qmfc2", 2: "cfc2", 5: "qmtc2", 6: "ctc2"}.get(i.rs)
            if i.rs == 8:
                i.op = {0: "bc2f", 1: "bc2t", 2: "bc2fl", 3: "bc2tl"}.get(i.rt)
    elif op == 0x1C:
        if i.funct == 0x08:
            i.op = MMI0.get(i.sa)
        elif i.funct == 0x09:
            i.op = MMI2.get(i.sa)
        elif i.funct == 0x28:
            i.op = MMI1.get(i.sa)
        elif i.funct == 0x29:
            i.op = MMI3.get(i.sa)
        else:
            i.op = MMI.get(i.funct)
    else:
        i.op = OPCODE.get(op)
    if i.op is None:
        i.op = "?"
    if i.op in ("j", "jal"):
        i.target = ((pc + 4) & 0xF0000000) | ((word & 0x03FFFFFF) << 2)
    elif i.is_branch:
        i.target = (pc + 4 + (i.imm << 2)) & 0xFFFFFFFF
    return i


def _xyzw(d):
    return "".join(c for b, c in ((8, "x"), (4, "y"), (2, "z"), (1, "w")) if d & b)


LOADS = {"lb", "lh", "lwl", "lw", "lbu", "lhu", "lwr", "lwu", "ldl", "ldr", "ld", "lq"}
STORES = {"sb", "sh", "swl", "sw", "sdl", "sdr", "swr", "sd", "sq"}


def disasm(i):
    op, g = i.op, GPR
    rs, rt, rd = g[i.rs], g[i.rt], g[i.rd]
    if op in ("nop", "syscall", "break", "sync", "eret", "ei", "di", "tlbr", "tlbwi", "tlbwr", "tlbp", "?"):
        return op
    if op in ("sll", "srl", "sra", "dsll", "dsrl", "dsra", "dsll32", "dsrl32", "dsra32"):
        return "%s %s, %s, %d" % (op, rd, rt, i.sa)
    if op in ("sllv", "srlv", "srav", "dsllv", "dsrlv", "dsrav"):
        return "%s %s, %s, %s" % (op, rd, rt, rs)
    if op == "jr":
        return "jr %s" % rs
    if op == "jalr":
        return "jalr %s, %s" % (rd, rs)
    if op in ("mfhi", "mflo", "mfhi1", "mflo1", "mfsa", "pmfhi", "pmflo"):
        return "%s %s" % (op, rd)
    if op in ("mthi", "mtlo", "mthi1", "mtlo1", "mtsa", "pmthi", "pmtlo"):
        return "%s %s" % (op, rs)
    if op in ("mult", "multu", "mult1", "multu1", "madd", "maddu", "madd1", "maddu1"):
        return "%s %s, %s, %s" % (op, rd, rs, rt) if i.rd else "%s %s, %s" % (op, rs, rt)
    if op in ("div", "divu", "div1", "divu1"):
        return "%s %s, %s" % (op, rs, rt)
    if op in ("j", "jal"):
        return "%s 0x%08X" % (op, i.target)
    if op in ("beq", "bne", "beql", "bnel"):
        return "%s %s, %s, 0x%08X" % (op, rs, rt, i.target)
    if op in ("blez", "bgtz", "blezl", "bgtzl", "bltz", "bgez", "bltzl", "bgezl", "bltzal",
              "bgezal", "bltzall", "bgezall"):
        return "%s %s, 0x%08X" % (op, rs, i.target)
    if op.startswith("bc"):
        return "%s 0x%08X" % (op, i.target)
    if op in ("addi", "addiu", "slti", "sltiu", "daddi", "daddiu"):
        return "%s %s, %s, %d" % (op, rt, rs, i.imm)
    if op in ("andi", "ori", "xori"):
        return "%s %s, %s, 0x%x" % (op, rt, rs, i.uimm)
    if op == "lui":
        return "lui %s, 0x%x" % (rt, i.uimm)
    if op in LOADS or op in STORES:
        return "%s %s, %d(%s)" % (op, rt, i.imm, rs)
    if op in ("lwc1", "swc1"):
        return "%s $f%d, %d(%s)" % (op, i.rt, i.imm, rs)
    if op in ("lqc2", "sqc2"):
        return "%s vf%d, %d(%s)" % (op, i.rt, i.imm, rs)
    if op in ("cache", "pref"):
        return "%s 0x%x, %d(%s)" % (op, i.rt, i.imm, rs)
    if op in ("mfc0", "mtc0"):
        return "%s %s, $%d" % (op, rt, i.rd)
    if op in ("mfc1", "mtc1"):
        return "%s %s, $f%d" % (op, rt, i.fs)
    if op in ("cfc1", "ctc1"):
        return "%s %s, $fcr%d" % (op, rt, i.fs)
    if op in ("qmfc2", "qmtc2"):
        return "%s%s %s, vf%d" % (op, ".i" if i.word & 1 else "", rt, i.rd)
    if op in ("cfc2", "ctc2"):
        return "%s%s %s, vi%d" % (op, ".i" if i.word & 1 else "", rt, i.rd)
    if op in ("mtsab", "mtsah"):
        return "%s %s, %d" % (op, rs, i.imm)
    if op.endswith(".s") or op == "cvt.s.w":
        if op in ("add.s", "sub.s", "mul.s", "div.s", "max.s", "min.s", "madd.s", "msub.s"):
            return "%s $f%d, $f%d, $f%d" % (op, i.fd, i.fs, i.ft)
        if op in ("sqrt.s",):
            return "%s $f%d, $f%d" % (op, i.fd, i.ft)
        if op == "rsqrt.s":
            return "%s $f%d, $f%d, $f%d" % (op, i.fd, i.fs, i.ft)
        if op in ("adda.s", "suba.s", "mula.s", "madda.s", "msuba.s") or op.startswith("c."):
            return "%s $f%d, $f%d" % (op, i.fs, i.ft)
        return "%s $f%d, $f%d" % (op, i.fd, i.fs)
    if op.startswith("v"):
        d = _xyzw(i.dest)
        bcs = "xyzw"[i.bc]
        if op.endswith("bc"):
            base = op[:-2]
            if base.endswith("a"):
                return "%s%s.%s acc, vf%d, vf%d" % (base, bcs, d, i.fs, i.ft)
            return "%s%s.%s vf%d, vf%d, vf%d" % (base, bcs, d, i.fd, i.fs, i.ft)
        if op in ("viadd", "visub", "viand", "vior"):
            return "%s vi%d, vi%d, vi%d" % (op, i.sa, i.rd, i.rt)
        if op == "viaddi":
            imm5 = i.sa - 32 if i.sa & 16 else i.sa
            return "viaddi vi%d, vi%d, %d" % (i.rt, i.rd, imm5)
        if op in ("vcallms", "vcallmsr"):
            return "%s 0x%04x" % (op, ((i.word >> 6) & 0x7FFF) * 8) if op == "vcallms" else op
        return "%s.%s vf%d, vf%d, vf%d" % (op, d, i.fd, i.fs, i.ft)
    if op.startswith("p") or op in ("plzcw",):
        return "%s %s, %s, %s" % (op, rd, rs, rt)
    return "%s %s, %s, %s" % (op, rd, rs, rt)


def load_elf(path):
    """(entry, segments [(vaddr, bytes)], sections {name: (addr, offset, size)})."""
    d = open(path, "rb").read()
    entry, phoff, shoff = struct.unpack_from("<III", d, 24)
    phentsize, phnum, shentsize, shnum, shstrndx = struct.unpack_from("<HHHHH", d, 42)
    segs = []
    for k in range(phnum):
        p = struct.unpack_from("<8I", d, phoff + k * phentsize)
        if p[0] == 1:
            segs.append((p[2], d[p[1]:p[1] + p[4]] + bytes(p[5] - p[4])))
    secs = {}
    sh = [struct.unpack_from("<10I", d, shoff + k * shentsize) for k in range(shnum)]
    stro = sh[shstrndx][4]
    for s in sh:
        name = d[stro + s[0]:d.index(b"\0", stro + s[0])].decode()
        secs[name] = (s[3], s[4], s[5])
    return entry, segs, secs


class Image:
    """Guest memory of the loaded ELF (one PT_LOAD segment on this game)."""

    def __init__(self, path):
        self.entry, segs, self.sections = load_elf(path)
        self.base, self.data = segs[0]
        self.text = (self.sections[".text"][0], self.sections[".text"][0] + self.sections[".text"][2])

    def word(self, addr):
        o = addr - self.base
        if 0 <= o <= len(self.data) - 4:
            return struct.unpack_from("<I", self.data, o)[0]
        return None

    def insn(self, addr):
        w = self.word(addr)
        return None if w is None else decode(w, addr)

    def in_text(self, addr):
        return self.text[0] <= addr < self.text[1]


def main():
    img = Image(sys.argv[1])
    if len(sys.argv) > 2 and sys.argv[2] == "--census":
        from collections import Counter
        c = Counter()
        for a in range(img.text[0], img.text[1], 4):
            c[decode(img.word(a), a).op] += 1
        tot = sum(c.values())
        for op, n in c.most_common():
            print("%-10s %8d  %5.2f %%" % (op, n, 100.0 * n / tot))
        return
    start = int(sys.argv[2], 16) if len(sys.argv) > 2 else img.entry
    count = int(sys.argv[3]) if len(sys.argv) > 3 else 40
    for a in range(start, start + 4 * count, 4):
        print(img.insn(a))


if __name__ == "__main__":
    main()
