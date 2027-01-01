"""Which registers hold a sign-extended 32-bit number, over the whole program.

ee2c.py already follows that inside each function (nar_step), but had to look at the upper half of the registers when a
function starts and after each call (17,000 tests, and as many reads of the upper half). Here the facts go from function
to function:
- at the entry of a function that is only called by jal/j: what is true at each of these calls. For a function whose
  address is taken (jalr, threads, callbacks of the system), only that a0 is narrow: it is the object, true at 19,264
  of the 19,314 jalr by the rules above; 38 pass on the a0 that such a function got, and the 12 others pass a pointer,
  or nothing at all;
- after a call: the saved registers, as they were (the MIPS ABI, but for FuncGen.NOT_ABI), and what the function is
  known to give back in v0 and v1.
These are facts about the EE program, whoever runs it: they hold too when the emulator comes back into the middle of a
function. What a function only assumes and checks (FuncGen.G) is not used here, for that reason; and a block that
belongs to several functions (tails in common) only knows what is true for all of them, since the emulator comes back
into any of them.

Checked at run time by -DEE_NAR_CHECK (EE_NAR in ee_rt.h): each fact is looked at where it is used.

Usage: python3 -I eenarrow.py <elf>   (figures only)
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

HL = {"hi": 32, "lo": 33, "hi1": 34, "lo1": 35}
GPR = (1 << 32) - 2
TOP = (1 << 36) - 2
NEVER = 1 << 40
ROOT = 1 << 29 | 1 << 31 | 1 << 4  # the stack and the return address are always addresses; a0: see above
BACK = 1 << 2 | 1 << 3  # v0, v1


def bits(regs):
    m = 0
    for r in regs:
        if r[0] == "r":
            m |= 1 << int(r[1:])
        elif r in HL:
            m |= 1 << HL[r]
    return m & ~1


def regs(m):
    return frozenset("r%d" % n for n in range(1, 32) if m >> n & 1)


class Truth:
    def __init__(self, p, live):
        """live: eelive.Live, for the functions, and those whose address is taken"""
        import ee2c
        self.c, self.p, self.funcs = ee2c, p, live.funcs
        self.keep = bits("r%d" % n for n in ee2c.FuncGen.KEPT)
        self.blocks = {}
        self.at = {}     # (function, block): what is true when the block starts
        self.into = {}   # function: what is true at its entry
        self.ret = {}    # function: what is true of v0, v1 when it returns
        self.taken = set(live.taken)
        # blocks in several functions: {start: what is true for all}
        count, start = {}, {}
        for f in self.funcs.values():
            for b in f.blocks.values():
                start[b.start] = start.get(b.start, 0) + 1
                for a in range(b.start, b.end + 4, 4):
                    count[a] = count.get(a, 0) + 1
        self.common = {x: TOP if n == count[x] else ROOT & ~(1 << 4) for x, n in start.items() if count[x] > 1}
        self.owners = {}
        for f in self.funcs.values():
            for x in f.blocks:
                if x in self.common:
                    self.owners.setdefault(x, []).append(f.entry)
        self.run()

    def one(self, i, sm):
        """(registers written, what has to be true for them to be narrow), or None"""
        if sm.emu:
            m = (1 << i.rt | 1 << i.rd) & GPR | 0xF << 32
            return m, NEVER
        d = bits((sm.defs | sm.cdefs) & (self.c.GPRS | set(HL)))
        if not d:
            return None
        # nar_step says it all: the registers that count are among those that are read
        names = {"r%d" % n for n in (i.rs, i.rt, i.rd) if n} | set(HL)
        out = lambda have: bool(self.c.nar_step(i, sm, frozenset(have)) & (sm.defs | sm.cdefs))
        if not out(names):
            return d, NEVER
        return d, bits(r for r in names if not out(names - {r}))

    def parts(self, b):
        r = self.blocks.get((b.start, b.end, b.kind))
        if r is None:
            from eelive import SLOTTED
            p, c = self.p, self.c
            slot = b.kind in SLOTTED
            body = [p.insn(a) for a in range(b.start, b.end - 4 if slot else b.end + 4, 4)]
            lst = [t for t in (self.one(i, sm) for i, sm in c.pair_sems(body)) if t]
            term = ds = None
            if slot:
                term, d = p.insn(b.end - 4), p.insn(b.end)
                ds = self.one(d, c.sem(d))
            r = self.blocks[b.start, b.end, b.kind] = lst, term, ds
        return r

    def function(self, e):
        """The facts inside a function, from those at its entry. Returns what it says to the functions that it calls,
        and what it gives back"""
        f = self.funcs[e]
        if e in self.common:
            was = self.common[e]
            self.common[e] = self.into[e] = was & self.into[e]
            if self.common[e] != was:
                self.again.update(self.owners[e])
        at = {e: self.into[e]}
        says, back = {}, None
        work = [e]
        calls = {}

        def to(x, m):
            if x in self.common:
                was = self.common[x]
                self.common[x] = m = was & m
                if m != was:
                    self.again.update(self.owners[x])
            old = at.get(x)
            new = m if old is None else old & m
            if x in f.blocks and new != old:
                at[x] = new
                if x not in work:
                    work.append(x)
        while work:
            s = work.pop()
            b = f.blocks[s]
            m = at[s]
            lst, term, ds = self.parts(b)
            for d, need in lst:
                m = m | d if m & need == need else m & ~d
            k = b.kind
            if term is not None:
                if term.op in ("jal", "jalr"):
                    m |= (1 << 31 if term.op == "jal" else 1 << term.rd) & ~1
                m0 = m
                if ds:
                    d, need = ds
                    m = m | d if m & need == need else m & ~d
            if k == "branch":
                to(b.succ[0], m)
                to(b.succ[1], m0 if term.likely else m)
            elif k in ("call", "callr", "tail", "dyn"):
                g = b.target if k in ("call", "tail") else None
                if g in self.funcs:
                    calls[s] = g, m
                    r = self.ret.get(g, BACK)
                else:
                    r = 0
                if k in ("call", "callr"):
                    kept = 1 << 29 if g in self.c.FuncGen.NOT_ABI else self.keep
                    for x in b.succ:
                        to(x, m & kept | r)
                else:
                    calls[s, "back"] = r
            elif k == "ret":
                calls[s, "back"] = m & BACK
            elif k == "syscall":
                for x in b.succ:
                    to(x, m & self.keep)
            else:
                for x in b.succ:
                    to(x, m)
        back = BACK
        for s, v in calls.items():
            if isinstance(s, tuple):
                back &= v
            else:
                says[v[0]] = says.get(v[0], TOP) & v[1]
        for x, m in at.items():
            self.at[e, x] = m
        return says, back

    def run(self):
        callers = {}
        for f in self.funcs.values():
            for b in f.blocks.values():
                if b.kind in ("call", "tail") and b.target in self.funcs:
                    callers.setdefault(b.target, set()).add(f.entry)
                for x in b.succ:  # goes into another function
                    if x not in f.blocks and x in self.funcs:
                        self.taken.add(x)
        work = [e for e in self.funcs if e in self.taken or e not in callers]
        root = set(work)
        self.into = {e: ROOT for e in work}
        queued = set(work)
        self.turns = 0
        while work:
            e = work.pop()
            queued.discard(e)
            self.turns += 1
            self.again = set()
            says, back = self.function(e)
            todo = [g for g in self.again if g != e]
            for g, m in says.items():
                if g in root:
                    continue
                old = self.into.get(g)
                new = m if old is None else old & m
                if new != old:
                    self.into[g] = new
                    todo.append(g)
            if back != self.ret.get(e):
                self.ret[e] = back
                todo.extend(callers.get(e, ()))
            for g in todo:
                if g not in queued and g in self.into:
                    queued.add(g)
                    work.append(g)

    def known(self, f):
        """{block: names of the registers known to be narrow when it starts}"""
        return {b: regs(self.at.get((f.entry, b), 0)) for b in f.blocks}


def main():
    import time
    from collections import Counter
    from eecfg import Program, load_dyn
    from eelive import Live
    p = Program(sys.argv[1])
    p.all_functions(load_dyn())
    L = Live(p)
    t = time.time()
    T = Truth(p, L)
    print("%d functions, %d reached, %d with their address taken; %d turns, %.1f s" % (len(T.funcs), len(T.into), len(T.taken), T.turns, time.time() - t))
    c = Counter(n for e, m in T.into.items() if e not in T.taken for n in regs(m))
    print("%d blocks belong to several functions" % len(T.common))
    print("known at the entry:", " ".join("%s:%d" % x for x in c.most_common()))
    print("v0 known at the return:", sum(1 for m in T.ret.values() if m & 4), "of", len(T.ret))


if __name__ == "__main__":
    main()
