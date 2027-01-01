"""Which registers still matter at each instruction of the EE program: liveness over the whole program.

A temporary that nobody reads again before writing it does not have to be put back in ee_state: without this, each
return and each call stored about ten of them. Worked out from the instructions, not from the ABI:
- live_in[f]: what function f, or anything it calls, may read before writing it;
- back[f]: what may still be read once f has returned: after each call of f; for a function whose address is taken,
  after each jalr too;
- through: live_in of all the functions whose address is taken (jalr, unknown jumps).
What is live is followed in three parts (three masks in one number), because reads of registers never set (paths that
do not happen, bit fields, printf saving all its possible arguments) would otherwise climb from caller to caller until
everything is live everywhere:
- OWN: read by the function itself, no call in between;
- PASSED: an argument that it passes on to a function without having set it;
- REST: a temporary read after a call of its own or after its return, or that a function it calls reads though it is
  not an argument.
All three count inside the function, where every value it computes is exact. Its callers are only asked for OWN and
PASSED, and a function that returns only for OWN: no compiler passes anything in the other ways, and the hand-written
code of the game does not either (poisoning, below).
The ABI only adds to that: the saved registers are live at every return, the results too for a function whose address is
taken, for the returns that no call explains (longjmp, end of a thread or of a callback). System calls read their arguments (PS2OS.cpp); thread switches
and interrupts save and restore every register whatever it holds.

Checked by poisoning (EE_DEAD in ee_rt.h, -DEE_POISON): at each call and return, every register that is dead by this
gets rubbish; the game must go on the same.

Usage: python3 -I eelive.py <elf>   (figures only)
"""
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

NAMES = ["r%d" % n for n in range(32)] + ["f%d" % n for n in range(32)] + ["hi", "lo", "hi1", "lo1", "facc", "fcc"]
BIT = {n: 1 << k for k, n in enumerate(NAMES)}
ALL = (1 << len(NAMES)) - 2  # not r0
SAVED = sum(BIT["r%d" % n] for n in list(range(16, 24)) + [28, 29, 30]) + sum(BIT["f%d" % n] for n in range(20, 32))
RESULTS = BIT["r2"] | BIT["r3"] | BIT["f0"]
SYSCALL = sum(BIT["r%d" % n] for n in list(range(2, 12)) + [28, 29, 31])
HILO = BIT["hi"] | BIT["lo"] | BIT["hi1"] | BIT["lo1"]
TEMPS = ALL & ~SAVED
ARGS = sum(BIT["r%d" % n] for n in list(range(4, 12)) + [31]) + sum(BIT["f%d" % n] for n in range(12, 20))  # and the return address
PART = len(NAMES)
FULL = (1 << PART) - 1
EACH = 1 | 1 << PART | 1 << 2 * PART
SLOTTED = ("branch", "call", "callr", "ret", "jtab", "tail", "dyn", "jump")
# jr that leave through a handler of C++ exceptions: the registers that __throw passes, and the saved ones
# the two functions that share the code of an unresolved jump table (0050C04C)
TABLE_CODE = {0x0050BD80, 0x0050C054}
UNWIND = {0x005A0270: 0, 0x005A0C48: 0, 0x005A0E30: 0}


def mask(regs):
    m = 0
    for r in regs:
        m |= BIT[r]
    return m & ~1


def names(m):
    return [n for k, n in enumerate(NAMES) if m >> k & 1]


def everything(m):
    return (m | m >> PART | m >> 2 * PART) & FULL


class Live:
    def __init__(self, p):
        self.p = p
        import ee2c
        self.ee2c = ee2c
        self.funcs = {e: p.function(e) for e in sorted(p.entries)}
        self.live_in = {e: 0 for e in self.funcs}
        self.back = {}
        self.block_in = {}
        self.through = 0
        self.after_jalr = 0
        self.taken = [e for e in self.funcs if e in p.data_ptrs or e in p.code_ptrs or e in p.dyn_entries or e == p.img.entry]
        self.back = {e: SAVED for e in self.funcs}
        self.back.update((e, SAVED | RESULTS) for e in self.taken)
        self.blocks = {}
        self.run()

    def one(self, i, sm):
        """(uses, defs) of an instruction that is not a jump"""
        if i.op == "syscall":
            return SYSCALL, 0
        if i.op in ("ei", "di", "break", "eret"):  # break: divisions by zero that do not happen
            return 0, 0
        if i.op == "?":
            return ALL, 0
        if i.op == "cfc2":
            return 0, (1 << i.rt) & ~1
        if i.op in ("ctc2", "mtc0"):
            return (1 << i.rt) & ~1, 0
        if i.op == "pmfhl":
            return HILO, (1 << i.rd) & ~1
        if sm.emu:  # run by the emulator: whatever its fields name
            return ((1 << i.rs | 1 << i.rt | 1 << i.rd) & ~1) | HILO, 0
        return mask(sm.uses | sm.cuses | sm.rmw), mask(sm.defs | sm.cdefs)

    def parts(self, b):
        """A block: [(pc, uses, defs)] of its body, then those of the jump and of its delay slot"""
        r = self.blocks.get((b.start, b.end, b.kind))
        if r is None:
            p, c = self.p, self.ee2c
            slot = b.kind in SLOTTED
            body = [p.insn(a) for a in range(b.start, b.end - 4 if slot else b.end + 4, 4)]
            lst = [(i.pc,) + self.one(i, sm) for i, sm in c.pair_sems(body)]
            term = ds = None
            if slot:
                t, d = p.insn(b.end - 4), p.insn(b.end)
                term = t, mask(c.FuncGen.term_uses(None, t)), BIT["r31"] if t.op == "jal" else (1 << t.rd) & ~1 if t.op == "jalr" else 0
                ds = self.one(d, c.sem(d))
            r = self.blocks[b.start, b.end, b.kind] = lst, term, ds
        return r

    def leaving(self, f, b):
        """What is live after block b: (after its delay slot when it goes to succ[0], and when it does not)"""
        nxt = lambda k: self.block_in.get((f.entry, b.succ[k]), 0)
        # what a function that is called reads: PASSED for the arguments, REST for the other temporaries
        reads = lambda m: m & ~TEMPS | (m & ARGS) << PART | (m & TEMPS & ~ARGS) << 2 * PART
        # what this function has to give back: REST, a temporary does not come from further than the last call
        # (a result does: it may be the one of the function called last)
        back = self.back[f.entry]
        gives = back & (~TEMPS | RESULTS) | (back & TEMPS & ~RESULTS) << 2 * PART
        k = b.kind
        if k == "branch":
            t = self.p.insn(b.end - 4)
            if t.op in ("beq", "beql", "bgez", "bgezl", "blez", "blezl") and t.rs == 0 and (t.op[:3] != "beq" or t.rt == 0):
                return nxt(0), 0  # always
            return (nxt(0), nxt(1)) if t.likely else (nxt(0) | nxt(1),) * 2
        if k in ("jump", "jtab"):
            v = 0
            for x in range(len(b.succ)):
                v |= nxt(x)
        elif k in ("call", "callr"):
            v = nxt(0) if b.succ else ALL
            # a result read after the call comes from the call; what the function that is called does not set, it asks for
            v = v & ~TEMPS & FULL | (everything(v) & TEMPS & ~RESULTS) << 2 * PART | reads(self.live_in.get(b.target, ALL) if k == "call" else self.through & (SAVED | ARGS))
        elif k == "ret" or k == "stop" and self.p.insn(b.end).op == "eret":  # eret: written as a way to come back
            v = gives
        elif k == "tail":
            v = reads(self.live_in.get(b.target, ALL)) | gives
        elif k == "dyn":
            v = SAVED | RESULTS | mask("r%d" % n for n in [4, 5, 6, 7, 31]) << 2 * PART if b.end - 4 in UNWIND else self.table() if f.entry in TABLE_CODE else reads(self.through) | gives | ALL
        elif k in ("fall", "syscall"):
            v = nxt(0) if b.succ else ALL
        else:
            v = ALL
        return v, v

    def table(self):
        """A jump through a table that eecfg.py does not find (0050C04C): anything in the same code"""
        v = 0
        for (e, s), m in self.block_in.items():
            if e in TABLE_CODE:
                v |= m
        return v

    def at(self, f, b):
        """What the function that is called at the end of block b has to give back"""
        return self.block_in.get((f.entry, b.succ[0]), 0) & FULL if b.succ else ALL

    def step(self, f, b, rec=None):
        """What is live at the start of block b. rec: {pc: what is live after the instruction}"""
        body, term, ds = self.parts(b)
        live, other = self.leaving(f, b)
        if term is not None:
            t, tu, td = term
            du, dd = ds
            if rec is not None:
                rec[t.pc + 4] = live
            live = du | (live & ~(dd * EACH))
            if b.kind == "branch" and t.likely:
                live |= other
            if rec is not None:
                rec[t.pc] = live
            live = (live & ~(td * EACH)) | tu
        for pc, u, d in reversed(body):
            if rec is not None:
                rec[pc] = live
            live = (live & ~(d * EACH)) | u
        return live

    def after(self, f):
        """{pc: names of the registers that are live after the instruction} for a whole function"""
        rec = {}
        for b in f.blocks.values():
            self.step(f, b, rec)
        return {pc: frozenset(names(everything(m))) for pc, m in rec.items()}

    def run(self):
        callers, sites, indirect = {}, [], []
        for f in self.funcs.values():
            for b in f.blocks.values():
                if b.kind in ("call", "tail") and b.target in self.live_in:
                    callers.setdefault(b.target, set()).add(f.entry)
                    sites.append((f, b))
                elif b.kind in ("callr", "dyn"):
                    indirect.append((f, b))
        work = set(self.funcs)
        self.rounds = 0
        while work:
            self.rounds += 1
            while work:
                e = work.pop()
                f = self.funcs[e]
                order = sorted(f.blocks, reverse=True)
                changed = True
                while changed:
                    changed = False
                    for s in order:
                        v = self.step(f, f.blocks[s])
                        if v != self.block_in.get((e, s)):
                            self.block_in[e, s] = v
                            changed = True
                v = self.block_in.get((e, e), 0)
                v = (v | v >> PART) & FULL
                if v != self.live_in[e]:
                    self.live_in[e] = v
                    work |= callers.get(e, set())
            back = dict(self.back)
            through, after_jalr = 0, 0
            for f, b in sites:
                back[b.target] |= self.back[f.entry] if b.kind == "tail" else self.at(f, b)
            for f, b in indirect:
                if b.kind == "callr":
                    after_jalr |= self.at(f, b)
                elif f.entry not in TABLE_CODE and b.end - 4 not in UNWIND:  # any function, whose return is this one's
                    after_jalr |= self.back[f.entry]
            for e in self.taken:
                back[e] |= after_jalr
                through |= self.live_in[e]
            work |= {e for e in back if back[e] != self.back[e]}
            if through != self.through:
                work |= {f.entry for f, _ in indirect}
            work |= {f.entry for f, b in indirect if b.kind == "dyn"} if through != self.through or back != self.back else set()
            self.back, self.through, self.after_jalr = back, through, after_jalr


def main():
    from eecfg import Program, load_dyn
    p = Program(sys.argv[1])
    p.all_functions(load_dyn())
    L = Live(p)
    print("rounds", L.rounds, "| functions", len(L.funcs), "taken", len(L.taken))
    temps = mask(["r1"] + ["r%d" % n for n in range(4, 16)] + ["r24", "r25"] + ["f%d" % n for n in range(1, 20)] + NAMES[64:])
    print("jalr may read:", " ".join(names(L.through)))
    print("still read after some jalr:", " ".join(names(L.after_jalr & temps)))
    c = Counter(bin(L.back[e] & temps).count("1") for e in L.funcs)
    print("temporaries live at the return -> functions:", sorted(c.items()))
    e = Counter(n for v in L.live_in.values() for n in names(v & temps))
    print("functions that read each at entry:", " ".join("%s:%d" % x for x in e.most_common()))


if __name__ == "__main__":
    main()
