"""Where each function keeps the registers it has to give back (s0-s7, fp, ra, f20-f31).

A compiled function that uses s0 puts the value of its caller in its frame (sd s0, 0(sp)), then uses s0 for itself, and
takes the old value back before it returns. Translated as it is, that costs two copies for each register at each call,
and forces the caller to have put its own registers in ee_state. In C, a local variable that nobody else touches does
the same for nothing: this module finds out, for each function and each of these registers, that it only does that, and
where the value of the caller would be at each instruction, for the only time somebody looks: when the program is left
in the middle of its calls (end of the time slice, system call), all the frames are filled at once.

States of a register at an instruction: (own, slot, back). own: the register still (or again) holds the value of the
caller; slot: offset in the stack, from the value of sp at the entry, where the function has put it (None: nowhere yet);
back: it has been taken from there again (often in the slot of a branch that is not always taken: the function may go on,
use the register and take the value once more).
A register is *regular* in a function if
- while it holds the caller's value, nobody reads it but the store that saves it;
- it is saved before the function writes it, always at a place that nothing else uses by its offset from sp;
- it holds the caller's value again at each return and tail call, taken back from there if it was put there: until it is
  taken back, the value of the caller is only looked for in the frame; after that, in both places.
sp must be known: moved by constants only, and back at its first value at each return.

Usage: python3 -I eesaved.py <elf>   (figures only)
"""
import os
import sys
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

SAVED = ["r%d" % n for n in list(range(16, 24)) + [30, 31]] + ["f%d" % n for n in range(20, 32)]
SET = frozenset(SAVED)
GIVEN = {"ret", "tail", "dyn"}
STORES = {"sb": 1, "sh": 2, "sw": 4, "sd": 8, "sq": 16, "swc1": 4, "sqc2": 16, "swl": 4, "swr": 4, "sdl": 8, "sdr": 8}
LOADS = {"lb": 1, "lbu": 1, "lh": 2, "lhu": 2, "lw": 4, "lwu": 4, "ld": 8, "lq": 16, "lwc1": 4, "lqc2": 16, "lwl": 4, "lwr": 4,
         "ldl": 8, "ldr": 8}


def signed(x):
    x &= 0xFFFFFFFF
    return x - (1 << 32) if x >> 31 else x


def span(op, o, n):
    """Bytes that an access at offset o touches (sp is a multiple of 16)"""
    if op in ("sdl", "ldl"):
        return o & ~7, o + 1
    if op in ("sdr", "ldr"):
        return o, (o | 7) + 1
    if op in ("swl", "lwl"):
        return o & ~3, o + 1
    if op in ("swr", "lwr"):
        return o, (o | 3) + 1
    return (o & ~15, (o & ~15) + 16) if n == 16 else (o, o + n)


class Saved:
    """The registers of function f: .bad[r]: why r is not regular; .at[pc]: before the instruction, (what has been added
    to sp since the entry, {r: (own, slot, back)})"""

    def __init__(self, ee2c, p, f):
        self.c, self.p, self.f = ee2c, p, f
        self.bad = {}
        self.odd = {}  # pc -> registers read there while they still belong to the caller
        self.state = {}  # block -> (sp, {r: (own, slot, back)})
        self.at = {}
        self.saves = {}  # pc -> register whose value for the caller is saved or taken back there
        self.sp_bad = None
        self.run()

    def spoil(self, r, why):
        self.bad.setdefault(r, why)

    def insns(self, b):
        slot = b.kind in ("branch", "call", "callr", "ret", "jtab", "tail", "dyn", "jump")
        body = [self.p.insn(a) for a in range(b.start, b.end - 4 if slot else b.end + 4, 4)]
        return body, self.p.insn(b.end - 4) if slot else None, self.p.insn(b.end) if slot else None

    def uses(self, i):
        sm = self.c.sem(i)
        if i.op == "?" or i.op == "syscall":
            return set(), set()
        if i.op in ("ei", "di", "break", "eret"):
            return set(), set()
        if i.op in ("cfc2", "mfc0", "cfc1"):  # the other field is not a register of the processor
            return set(), {"r%d" % i.rt} - {"r0"}
        if i.op in ("ctc2", "mtc0", "ctc1"):
            return {"r%d" % i.rt} - {"r0"}, set()
        if sm.emu:
            return {"r%d" % x for x in (i.rs, i.rt, i.rd)} - {"r0"}, set()
        return sm.uses | sm.cuses | sm.rmw, sm.defs | sm.cdefs

    def step(self, i, sp, st, note):
        op = i.op
        if i.rs == 29 and op in STORES and sp is not None:
            o = sp + signed(i.imm)
            r = ("f%d" % (i.ft if hasattr(i, "ft") else i.rt)) if op == "swc1" else "r%d" % i.rt if op in ("sd", "sq", "sw") else None
            if r in st and st[r][0] and op in ("sd", "swc1", "sq", "sw"):
                if op == "sw":
                    self.spoil(r, "saved by sw")
                st = dict(st)
                st[r] = (True, o, False)
                if note:
                    self.saves[i.pc] = ("save", r, o, op)
                return sp, st
            # something else over a slot
            lo, hi = span(op, o, STORES[op])
            for q, (own, slot, back) in st.items():
                if slot is not None and lo < slot + (4 if q[0] == "f" else 8) and slot < hi:
                    if own:
                        st = dict(st)
                        st[q] = (True, None, False)
                    else:
                        self.spoil(q, "its place is written")
        if i.rs == 29 and op in LOADS and sp is not None:
            o = sp + signed(i.imm)
            r = ("f%d" % (i.ft if hasattr(i, "ft") else i.rt)) if op == "lwc1" else "r%d" % i.rt
            if r in st and op in ("ld", "lwc1", "lq") and st[r][1] == o:
                st = dict(st)
                st[r] = (True, o, True)
                if note:
                    self.saves[i.pc] = ("back", r, o, op)
                return sp, st
            lo, hi = span(op, o, LOADS[op])
            for q, (own, slot, back) in st.items():
                if slot is not None and lo < slot + (4 if q[0] == "f" else 8) and slot < hi:
                    self.spoil(q, "its place is read")
        u, d = self.uses(i)
        for r in u & SET:
            if st[r][0] and note:
                self.odd.setdefault(i.pc, set()).add(r)
        if "r29" in d:
            if op in ("addiu", "daddiu") and i.rs == 29 and i.rt == 29 and sp is not None:
                sp += signed(i.imm)
            else:
                sp = None
                self.sp_bad = self.sp_bad or "sp by %s at %08X" % (op, i.pc)
        for r in d & SET:
            own, slot, back = st[r]
            if slot is None:
                self.spoil(r, "written before it is saved: %s at %08X" % (op, i.pc))
            if st[r][0]:
                st = dict(st)
                st[r] = (False, slot, False)
        return sp, st

    def block(self, b, sp, st, note=False):
        body, t, ds = self.insns(b)
        for i in body:
            if note:
                self.at[i.pc] = sp, st
            sp, st = self.step(i, sp, st, note)
        outs = []
        if t is None:
            return [(x, sp, st) for x in b.succ]
        if note:
            self.at[t.pc] = sp, st
        tu = self.c.FuncGen.term_uses(None, t)
        if b.kind != "ret":
            for r in tu & SET:
                if st[r][0] and note:
                    self.odd.setdefault(t.pc, set()).add(r)
        elif not st["r31"][0]:
            self.spoil("r31", "returns somewhere else at %08X" % t.pc)
        before = sp, st
        if b.kind in ("call", "callr"):
            link = "r31" if t.op == "jal" else "r%d" % t.rd
            if link in SET:
                if link != "r31":
                    self.spoil(link, "link")
                own, slot, back = st[link]
                if slot is None and b.succ and self.returns(b):
                    self.spoil(link, "call at %08X before it is saved" % t.pc)
                st = dict(st)
                st[link] = (False, slot, False)
            elif link != "r0":
                self.spoil("r31", "jalr with another link")
        if note:
            self.at[ds.pc] = sp, st
        sp, st = self.step(ds, sp, st, note)
        if b.kind in GIVEN:
            if sp != 0:
                self.sp_bad = self.sp_bad or "sp is %s at the return %08X" % (sp, t.pc)
            for r, (own, slot, back) in st.items():
                if not own and not (r == "r31" and b.kind == "ret"):
                    self.spoil(r, "not given back at %08X" % t.pc)
                elif own and slot is not None and not back:
                    self.spoil(r, "saved and not taken back at %08X" % t.pc)
        if t.op in ("beq", "beql") and t.rs == t.rt:
            return [(b.succ[0], sp, st)]  # always
        if t.is_branch and t.likely:
            return [(b.succ[0], sp, st), (b.succ[1], *before)]
        return [(x, sp, st) for x in b.succ]

    def returns(self, b):
        return True

    def run(self):
        f = self.f
        self.state[f.entry] = 0, {r: (True, None, False) for r in SAVED}
        work = [f.entry]
        while work:
            s = work.pop()
            for x, sp, st in self.block(f.blocks[s], *self.state[s]):
                if x not in f.blocks:
                    continue
                old = self.state.get(x)
                if old is None:
                    new = sp, st
                else:
                    nsp = sp if sp == old[0] else None
                    if nsp is None and (sp is not None and old[0] is not None):
                        self.sp_bad = self.sp_bad or "sp differs at %08X" % x
                    n = {}
                    for r in SAVED:
                        a, b = st[r], old[1][r]
                        slot = a[1] if a[1] == b[1] else None
                        own = a[0] and b[0]
                        if not own and slot is None:
                            self.spoil(r, "in two places at %08X" % x)
                        n[r] = (own, slot, own and slot is not None and a[2] and b[2])
                    new = nsp, n
                if old != new:
                    self.state[x] = new
                    if x not in work:
                        work.append(x)
        for s in f.blocks:
            if s in self.state:
                self.block(f.blocks[s], *self.state[s], note=True)
        self.used = {v[1] for v in self.saves.values()}


def main():
    import ee2c
    from eecfg import Program, load_dyn
    p = Program(sys.argv[1])
    p.all_functions(load_dyn())
    why, n, sp, funcs = Counter(), 0, Counter(), {}
    regs = Counter()
    for e, f in sorted(p.funcs.items()):
        s = Saved(ee2c, p, f)
        funcs[e] = s
        n += 1
        if s.sp_bad:
            sp[s.sp_bad.split(" at ")[0]] += 1
        for r in s.used:
            regs["saved"] += 1
        for r, w in s.bad.items():
            regs["bad"] += 1
            why[w.split(" at ")[0]] += 1
    print(n, "functions;", dict(regs), "; sp:", dict(sp))
    print("registers:", why.most_common(30))
    print("read without a value:", sum(1 for s in funcs.values() if s.odd), "functions,", sum(1 for e, s in funcs.items() if s.odd and (e in p.data_ptrs or e in p.code_ptrs)), "of them taken")
    callers = {}
    for e, f in p.funcs.items():
        for b in f.blocks.values():
            if b.kind in ("call", "tail"):
                callers.setdefault(b.target, set()).add(e)
    for e, s in funcs.items():
        if s.odd:
            print("  %08X: %s | called by %s" % (e, "; ".join("%08X %s %s" % (a, p.insn(a).op, " ".join(sorted(r))) for a, r in list(s.odd.items())[:14]), " ".join("%08X" % x for x in sorted(callers.get(e, []))[:6])))
    odd = [e for e, s in funcs.items() if s.bad or s.sp_bad]
    print(len(odd), "functions with something irregular")
    for e in odd[:int(os.environ.get("N", 60))]:
        s = funcs[e]
        print("%08X %s %s" % (e, "taken" if e in p.data_ptrs or e in p.code_ptrs or e in p.dyn_entries else "", s.sp_bad or ""), "; ".join("%s: %s" % x for x in list(s.bad.items())[:3]), "| called by", " ".join("%08X" % x for x in sorted(callers.get(e, []))[:8]))


if __name__ == "__main__":
    main()
