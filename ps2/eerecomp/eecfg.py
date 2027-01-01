"""Control flow of the EE program: function entries, bodies, jump tables.

Entries: the ELF entry, jal targets, words in .data/.rodata that point at a
function start in .text (C++ vtables, callbacks), and extra addresses given
by the caller (block starts Play! executed). A function body is every
instruction reachable from its entry through branches and jumps that stay in
the function: jal/jalr are calls, `jr ra` returns, `j` to another entry is a
tail call, `jr` through a recognised switch table jumps to the table's
targets, any other `jr` leaves to the runtime.

Usage: python3 -I eecfg.py <elf> [--stats | --func <hex>]
"""
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from eedis import Image, decode  # noqa: E402

TERMINATORS = {"jr", "j", "eret"}


class Block:
    __slots__ = ("start", "end", "succ", "kind", "target", "table")

    def __init__(self, start):
        self.start = start
        self.end = start      # address of the last instruction (delay slot included)
        self.succ = []        # successor block starts inside the function
        self.kind = None      # fall, branch, call, callr, ret, jtab, tail, dyn, syscall, stop
        self.target = None    # call / tail-call target
        self.table = None     # jump table (address, [targets])


class Function:
    def __init__(self, entry):
        self.entry = entry
        self.blocks = {}      # start -> Block
        self.calls = set()
        self.problems = []


class Program:
    def __init__(self, elf, extra_entries=()):
        self.img = Image(elf)
        t0, t1 = self.img.text
        self.ins = {}
        self.jal_targets = Counter()
        for a in range(t0, t1, 4):
            i = self.insn(a)
            if i.op == "jal" and self.img.in_text(i.target):
                self.jal_targets[i.target] += 1
        self.jtabs = self._all_jump_tables()
        self.case_labels = {t for _, ts in self.jtabs.values() for t in ts}
        self.data_ptrs = self._data_pointers()
        self.code_ptrs = self._code_pointers()
        self.entries = set(self.jal_targets) | set(self.data_ptrs) | set(self.code_ptrs) | {self.img.entry}
        self.entries |= {e for e in extra_entries if self.img.in_text(e)}
        self.funcs = {}
        self.dyn_entries = set()

    def insn(self, a):
        i = self.ins.get(a)
        if i is None:
            w = self.img.word(a)
            if w is None:
                return None
            i = self.ins[a] = decode(w, a)
        return i

    def _data_pointers(self):
        """Words of .data/.rodata pointing at a plausible function start."""
        out = Counter()
        t0, t1 = self.img.text
        for name in (".data", ".rodata"):
            a, _, size = self.img.sections[name]
            for x in range(a, a + size, 4):
                w = self.img.word(x)
                if w is None or not (t0 <= w < t1) or w & 3:
                    continue
                if w in self.jal_targets or (w not in self.case_labels and self._looks_like_start(w)):
                    out[w] += 1
        return out

    def _code_pointers(self):
        """Addresses of .text built in code with lui + addiu/ori (callbacks,
        thread entry points) that look like function starts."""
        out = Counter()
        t0, t1 = self.img.text
        for a in range(t0, t1, 4):
            i = self.insn(a)
            if i.op != "lui":
                continue
            # the matching low half is usually within a few instructions
            for b in range(a + 4, min(a + 4 * 12, t1), 4):
                j = self.insn(b)
                if j.op in ("addiu", "daddiu", "ori") and j.rs == i.rt:
                    v = ((i.uimm << 16) + (j.uimm if j.op == "ori" else j.imm)) & 0xFFFFFFFF
                    if t0 <= v < t1 and not v & 3 and (v in self.jal_targets or self._looks_like_start(v)):
                        out[v] += 1
                    break
                if i.rt in self._writes(j) or j.op in ("jr", "j"):
                    break
        return out

    def _looks_like_start(self, a):
        """The code before ends a function: jr/j + delay slot, possibly
        followed by nop padding (the delay slot itself may be a nop); or the
        word is a stack frame allocation (addiu sp, sp, -N)."""
        i = self.insn(a)
        if i is not None and i.op == "addiu" and i.rs == 29 and i.rt == 29 and i.imm < 0:
            return True
        b = a - 4
        while b > self.img.text[0] and self.insn(b).op == "nop":
            b -= 4
        for x in (b, b - 4):
            p = self.insn(x)
            if p is not None and p.op in ("jr", "j"):
                return True
        return False

    # ---- jump tables -------------------------------------------------
    WINDOW = 24
    # tables whose address is worked out too far from the jump: {jr: (address, entries)}
    TABLES = {0x0050C04C: (0x0067A0C0, 33)}

    def _writer(self, reg, pc, lim):
        """Last instruction before pc (not before lim) that writes reg."""
        a = pc - 4
        while a >= lim:
            i = self.insn(a)
            if reg in self._writes(i):
                return i
            a -= 4
        return None

    def _const(self, reg, pc, lim):
        """Value of reg just before pc if built from lui/addiu/ori, else None."""
        if reg == 0:
            return 0
        i = self._writer(reg, pc, lim)
        if i is None:
            return None
        if i.op == "lui":
            return (i.uimm << 16) & 0xFFFFFFFF
        if i.op in ("addiu", "daddiu"):
            v = self._const(i.rs, i.pc, lim)
            return None if v is None else (v + i.imm) & 0xFFFFFFFF
        if i.op == "ori":
            v = self._const(i.rs, i.pc, lim)
            return None if v is None else v | i.uimm
        return None

    def jump_table(self, jr):
        """(table address, targets) of a `jr reg` that reads a switch table,
        else None. GCC: sltiu t, idx, N; beq t, zero, default; sll; lui;
        addiu; addu; lw reg, off(base); jr reg (in several orders)."""
        if jr.pc in self.TABLES:
            table, n = self.TABLES[jr.pc]
            return table, [self.img.word(table + 4 * k) for k in range(n)]
        lim = jr.pc - 4 * self.WINDOW
        lw = self._writer(jr.rs, jr.pc, lim)
        if lw is None or lw.op != "lw":
            return None
        table = None
        ad = self._writer(lw.rs, lw.pc, lim)
        if ad is not None and ad.op in ("addu", "daddu"):
            for base in (ad.rs, ad.rt):
                c = self._const(base, ad.pc, lim)
                if c is not None:
                    table = (c + lw.imm) & 0xFFFFFFFF
                    break
        if table is None:
            return None
        bound = None
        a = lw.pc - 4
        while a >= lim:
            i = self.insn(a)
            if i.op == "sltiu" and i.imm > 0:
                bound = i.imm
                break
            a -= 4
        if bound is None or bound > 1024:
            return None
        targets = []
        for k in range(bound):
            w = self.img.word(table + 4 * k)
            if w is None or not self.img.in_text(w) or w & 3:
                return None
            targets.append(w)
        return table, targets

    def _all_jump_tables(self):
        out = {}
        t0, t1 = self.img.text
        for a in range(t0, t1, 4):
            i = self.insn(a)
            if i.op == "jr" and i.rs != 31:
                jt = self.jump_table(i)
                if jt:
                    out[a] = jt
        return out

    @staticmethod
    def _writes(i):
        op = i.op
        if op in ("addiu", "addi", "daddiu", "daddi", "slti", "sltiu", "andi", "ori", "xori", "lui") or \
                op in ("lb", "lbu", "lh", "lhu", "lw", "lwu", "ld", "lwl", "lwr", "ldl", "ldr", "lq",
                       "mfc1", "cfc1", "mfc0", "qmfc2", "cfc2"):
            return {i.rt}
        if op in ("jal", "bltzal", "bgezal", "bltzall", "bgezall"):
            return {31}
        if op in ("sb", "sh", "sw", "sd", "sq", "swl", "swr", "sdl", "sdr", "swc1", "sqc2", "nop",
                  "j", "jr", "beq", "bne", "blez", "bgtz", "bltz", "bgez", "beql", "bnel",
                  "blezl", "bgtzl", "bltzl", "bgezl", "mult", "multu", "div", "divu"):
            return set() if op not in ("mult", "multu") or not i.rd else {i.rd}
        return {i.rd}

    # ---- bodies ------------------------------------------------------
    def function(self, entry):
        f = self.funcs.get(entry)
        if f is not None:
            return f
        f = self.funcs[entry] = Function(entry)
        work = [entry]
        starts = set()
        while work:
            s = work.pop()
            if s in starts:
                continue
            starts.add(s)
            b = Block(s)
            a = s
            while True:
                i = self.insn(a)
                if i is None or not self.img.in_text(a):
                    f.problems.append("runs out of .text at %08X" % a)
                    b.kind, b.end = "stop", a - 4
                    break
                op = i.op
                if i.has_delay:
                    b.end = a + 4
                    nxt = a + 8
                    if i.is_branch:
                        b.kind = "branch"
                        b.succ = [i.target, nxt]
                        if op in ("bltzal", "bgezal", "bltzall", "bgezall"):
                            f.problems.append("branch-and-link at %08X" % a)
                    elif op == "jal":
                        b.kind, b.target, b.succ = "call", i.target, [nxt]
                        f.calls.add(i.target)
                    elif op == "jalr":
                        b.kind, b.succ = "callr", [nxt]
                    elif op == "jr":
                        if i.rs == 31:
                            b.kind = "ret"
                        else:
                            jt = self.jtabs.get(a)
                            if jt:
                                b.kind, b.table, b.succ = "jtab", jt, sorted(set(jt[1]))
                            else:
                                b.kind = "dyn"
                    elif op == "j":
                        if i.target in self.entries and i.target != entry:
                            b.kind, b.target = "tail", i.target
                        else:
                            b.kind, b.succ = "jump", [i.target]
                    break
                if op in ("syscall", "ei"):  # the emulator does what comes with it: a place to go on from
                    b.kind, b.end, b.succ = "syscall", a, [a + 4]
                    break
                if op == "eret":
                    b.kind, b.end = "stop", a
                    break
                a += 4
                if a in starts or a in f.blocks:
                    b.kind, b.end, b.succ = "fall", a - 4, [a]
                    break
            f.blocks[s] = b
            work.extend(x for x in b.succ if x not in starts)
        self._split_overlaps(f)
        return f

    @staticmethod
    def _split_overlaps(f):
        """A branch into the middle of a block splits it: the first part falls
        through to the second."""
        starts = sorted(f.blocks)
        for s in starts:
            b = f.blocks[s]
            inner = [x for x in starts if s < x <= b.end]
            if not inner:
                continue
            cut = inner[0]
            if b.kind == "branch" and cut == b.end:
                continue  # a loop that starts at the delay slot of the branch over it (00598DA8): both have the instruction
            first = Block(s)
            first.end, first.kind, first.succ = cut - 4, "fall", [cut]
            f.blocks[s] = first
            # the block starting at `cut` was decoded separately and covers the rest

    def all_functions(self, dyn_blocks=()):
        """All bodies. Block starts seen executing (dyn_blocks) that no body
        covers become entries of their own."""
        for e in sorted(self.entries):
            self.function(e)
        if dyn_blocks:
            covered = self.covered()
            for a in sorted(x for x in dyn_blocks if self.img.in_text(x) and x not in covered):
                if a not in covered:
                    self.entries.add(a)
                    self.dyn_entries.add(a)
                    f = self.function(a)
                    for b in f.blocks.values():
                        covered.update(range(b.start, b.end + 4, 4))
        return self.funcs

    def covered(self):
        c = set()
        for f in self.funcs.values():
            for b in f.blocks.values():
                c.update(range(b.start, b.end + 4, 4))
        return c


def stats(p):
    funcs = p.all_functions()
    kinds = Counter()
    ninsn = 0
    covered = set()
    probs = Counter()
    for f in funcs.values():
        for b in f.blocks.values():
            kinds[b.kind] += 1
            for a in range(b.start, b.end + 4, 4):
                covered.add(a)
        for pr in f.problems:
            probs[pr.split(" at ")[0]] += 1
    t0, t1 = p.img.text
    nt = (t1 - t0) // 4
    nop_unc = sum(1 for a in range(t0, t1, 4) if a not in covered and p.insn(a).op == "nop")
    print("entries %d (jal targets %d, data pointers %d, code pointers %d, seen executing %d)" % (
        len(p.entries), len(p.jal_targets), len(p.data_ptrs), len(p.code_ptrs), len(p.dyn_entries)))
    print("blocks by exit:", dict(kinds))
    print(".text words covered %d / %d (%.1f %%), uncovered non-nop %d" % (
        len(covered), nt, 100.0 * len(covered) / nt, nt - len(covered) - nop_unc))
    print("problems:", dict(probs))


def show(p, entry):
    f = p.function(entry)
    for s in sorted(f.blocks):
        b = f.blocks[s]
        print("block %08X..%08X %s %s%s" % (s, b.end, b.kind, " ".join("%08X" % x for x in b.succ),
                                            " -> %08X" % b.target if b.target else ""))
        for a in range(s, b.end + 4, 4):
            print("   ", p.insn(a))
    for pr in f.problems:
        print("problem:", pr)


def load_dyn(path=None):
    path = path or os.path.join(os.path.dirname(os.path.abspath(__file__)), "dynblocks.txt")
    if not os.path.exists(path):
        return []
    return [int(x, 16) for x in open(path)]


def main():
    p = Program(sys.argv[1])
    p.all_functions(load_dyn())
    if "--func" in sys.argv:
        show(p, int(sys.argv[sys.argv.index("--func") + 1], 16))
    else:
        stats(p)


if __name__ == "__main__":
    main()
