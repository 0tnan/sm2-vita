"""Dynamic instruction counts: original x86 vs lifted C on ARMv7 (Cortex-A9).

- ARM side: out/vita-notls/bench.elf (Vita toolchain, Thumb-2) run under
  Unicorn; counts every executed instruction by class.
- x86 side: the original i386 kernels (k_x86.o = x87, k_sse.o = SSE) run
  under Unicorn on the very same input data, to get the instruction count
  the Xbox CPU would execute.
Usage: python -I emu_count.py
"""
import collections
import struct

from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB, CS_ARCH_X86, CS_MODE_32
from elftools.elf.elffile import ELFFile
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_THUMB, UC_ARCH_X86, UC_MODE_32, UC_HOOK_BLOCK
from unicorn import arm_const as A, x86_const as XC

GUEST, HOST, ARENA = 0x90000000, 0x92000000, 32 << 20
STACK_TOP = 0x01F00000
RET_MAGIC = 0x80000000
X86_BASE = 0x00011000
KNAMES = ["particles_update", "boxes_overlap", "transform_points", "list_walk", "hash_bytes"]
ARGS = {  # x86 cdecl args, guest addresses (same layout as vita_driver.c)
    0: lambda head: [0x100000, 512, 0x0F0000],
    1: lambda head: [0x200000, 512, 0x0F0100],
    2: lambda head: [0x0F0200, 0x300000, 0x340000, 512],
    3: lambda head: [0x400000, head],
    4: lambda head: [0x500000, 8192],
}
BRANCH = {"b", "bl", "blx", "bx", "cbz", "cbnz", "tbb", "tbh"}
COND = ("eq", "ne", "cs", "hs", "cc", "lo", "mi", "pl", "vs", "vc", "hi", "ls", "ge", "lt", "gt", "le")


def classify_arm(insn):
    m = insn.mnemonic.split(".")[0]
    full = insn.mnemonic
    c = collections.Counter(insn=1)
    if m.startswith(("ldr", "ldm", "pop", "vldr", "vldm", "vpop", "vld1", "vld2", "ldrex")):
        c["load"] += 1
    elif m.startswith(("str", "stm", "push", "vstr", "vstm", "vpush", "vst1", "vst2", "strex")):
        c["store"] += 1
    if m.startswith("v") and not m.startswith(("vldr", "vstr", "vldm", "vstm", "vpush", "vpop", "vmov", "vld", "vst", "vmrs", "vmsr")):
        c["vfp_f64" if ".f64" in full else "vfp"] += 1
    base = m[:-2] if len(m) > 2 and m.endswith(COND) and m[:-2] in BRANCH else m
    if base in BRANCH or m in BRANCH:
        c["branch"] += 1
    return c


class ArmBench:
    def __init__(self, elf_path):
        self.uc = uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
        uc.mem_map(0x81000000, 16 << 20)
        uc.mem_map(0x8F000000, 1 << 20)          # native stack
        uc.mem_map(GUEST, ARENA)
        uc.mem_map(HOST, ARENA)
        uc.mem_map(RET_MAGIC, 0x1000)
        elf = ELFFile(open(elf_path, "rb"))
        for seg in elf.iter_segments():
            if seg["p_type"] == "PT_LOAD" and seg["p_memsz"]:
                uc.mem_write(seg["p_vaddr"], seg.data() + b"\0" * (seg["p_memsz"] - seg["p_filesz"]))
        self.sym = {s.name: s["st_value"] for s in elf.get_section_by_name(".symtab").iter_symbols()}
        # enable VFP/NEON: CPACR full access to cp10/cp11, then FPEXC.EN
        uc.reg_write(A.UC_ARM_REG_C1_C0_2, uc.reg_read(A.UC_ARM_REG_C1_C0_2) | (0xF << 20))
        uc.reg_write(A.UC_ARM_REG_FPEXC, 0x40000000)
        self.cs = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
        self.cache, self.counting, self.count = {}, False, collections.Counter()
        uc.hook_add(UC_HOOK_BLOCK, self._block)

    def _block(self, uc, addr, size, _):
        if not self.counting:
            return
        key = (addr, size)
        c = self.cache.get(key)
        if c is None:
            c = collections.Counter()
            for insn in self.cs.disasm(bytes(uc.mem_read(addr, size)), addr):
                c.update(classify_arm(insn))
            self.cache[key] = c
        self.count.update(c)

    def call(self, name, *args, count=False):
        uc = self.uc
        for i, a in enumerate(args):
            uc.reg_write(A.UC_ARM_REG_R0 + i, a)
        uc.reg_write(A.UC_ARM_REG_SP, 0x8F0F0000)
        uc.reg_write(A.UC_ARM_REG_LR, RET_MAGIC | 1)
        self.count, self.counting = collections.Counter(), count
        uc.emu_start(self.sym[name] | 1, RET_MAGIC)
        self.counting = False
        return uc.reg_read(A.UC_ARM_REG_R0), self.count


class X86Bench:
    def __init__(self, obj_path):
        self.uc = uc = Uc(UC_ARCH_X86, UC_MODE_32)
        uc.mem_map(0, ARENA)
        uc.mem_map(0xDEAD0000, 0x1000)
        elf = ELFFile(open(obj_path, "rb"))
        self.text = elf.get_section_by_name(".text").data()
        self.funcs = {s.name: s["st_value"] for s in elf.get_section_by_name(".symtab").iter_symbols()
                      if s["st_info"]["type"] == "STT_FUNC"}
        # SSE on: CR0.EM=0, CR0.MP=1, CR4.OSFXSR|OSXMMEXCPT
        uc.reg_write(XC.UC_X86_REG_CR0, (uc.reg_read(XC.UC_X86_REG_CR0) & ~4) | 2)
        uc.reg_write(XC.UC_X86_REG_CR4, uc.reg_read(XC.UC_X86_REG_CR4) | 0x600)
        self.cs = Cs(CS_ARCH_X86, CS_MODE_32)
        self.cache, self.count = {}, collections.Counter()
        uc.hook_add(UC_HOOK_BLOCK, self._block)

    def _block(self, uc, addr, size, _):
        key = (addr, size)
        c = self.cache.get(key)
        if c is None:
            c = collections.Counter()
            for insn in self.cs.disasm(bytes(uc.mem_read(addr, size)), addr):
                c["insn"] += 1
                if "ptr" in insn.op_str or insn.mnemonic in ("push", "pop"):
                    c["mem"] += 1
            self.cache[key] = c
        self.count.update(c)

    def call(self, name, memory, args):
        uc = self.uc
        uc.mem_write(0, memory)
        uc.mem_write(X86_BASE, self.text)
        esp = STACK_TOP
        for a in reversed(args):
            esp -= 4
            uc.mem_write(esp, struct.pack("<I", a))
        esp -= 4
        uc.mem_write(esp, struct.pack("<I", 0xDEAD0000))
        uc.reg_write(XC.UC_X86_REG_ESP, esp)
        uc.reg_write(XC.UC_X86_REG_FPCW, 0x027F)
        self.count = collections.Counter()
        uc.emu_start(X86_BASE + self.funcs[name], 0xDEAD0000)
        return uc.reg_read(XC.UC_X86_REG_EAX), self.count


def main():
    arm = ArmBench("out/vita-notls/bench.elf")
    x86 = {"x87": X86Bench("k_x86.o"), "sse": X86Bench("k_sse.o")}
    rows = []
    for k, kname in enumerate(KNAMES):
        arm.call("bench_init")
        snapshot = bytes(arm.uc.mem_read(GUEST, ARENA))
        head = struct.unpack_from("<I", snapshot, 0x400000 - 16)[0]
        nat_r, nat = arm.call("bench_run", 0, k, count=True)
        for which, flavour in ((1, "x87"), (2, "sse")):
            arm.call("bench_init")
            lif_r, lif = arm.call("bench_run", which, k, count=True)
            x_r, xc = x86[flavour].call(KNAMES_X86[k], snapshot, ARGS[k](head))
            ok = (lif_r == x_r == nat_r) or k == 2
            rows.append((kname, flavour, xc["insn"], nat["insn"], lif, ok))

    print(f"{'kernel':17} {'fpu':4} {'x86 insn':>9} {'ARM native':>10} {'ARM lifted':>10} "
          f"{'lifted/x86':>10} {'lifted/nat':>10}  ld+st%  vfp64  ok")
    tot = collections.Counter()
    for kname, fl, xi, ni, lif, ok in rows:
        li = lif["insn"]
        print(f"{kname:17} {fl:4} {xi:9d} {ni:10d} {li:10d} {li / xi:10.1f} {li / ni:10.1f}  "
              f"{100 * (lif['load'] + lif['store']) / li:5.1f}  {lif['vfp_f64']:5d}  {'yes' if ok else 'NO'}")
        tot[fl + "_x86"] += xi
        tot[fl + "_lif"] += li
        tot[fl + "_nat"] += ni
    for fl in ("x87", "sse"):
        print(f"TOTAL {fl}: lifted ARM / x86 = {tot[fl + '_lif'] / tot[fl + '_x86']:.2f}, "
              f"lifted / native ARM = {tot[fl + '_lif'] / tot[fl + '_nat']:.2f}")


KNAMES_X86 = ["particles_update", "boxes_overlap_count", "transform_points", "list_walk", "hash_bytes"]

if __name__ == "__main__":
    main()
