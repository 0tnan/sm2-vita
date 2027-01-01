"""Static recompiler: EE (MIPS R5900) functions -> C.

One C function per MIPS function (eecfg.py finds them):
    void f_XXXXXXXX(ee_state *s, uint32_t at)
at = 0 enters at the start, otherwise at a resume point (call return
addresses, loop heads, the instruction after an exit to the emulator).

Registers: a GPR (low 64 bits, r1..r31) or FPR (f0..f31) lives in a C local
only while it is dirty (written since the last store to ee_state); clean
ones are read from ee_state where they are used (lazify). Dirty locals are
stored on edges whose target does not expect them, before calls and at exits
(dirty_flow), but for those that nobody reads again (eelive.py, over the whole program). hi/lo/hi1/lo1, the FPU accumulator and condition flag are
loaded when live (liveness). The upper 64 bits of GPRs, SA and VU0 stay in
ee_state: instructions that use them store their operands first.

Cheaper C for the 32-bit Cortex-A9, all exact (checked against Play!):
- narrow values: a GPR known to hold a sign-extended 32-bit value is read
  as (int64_t)(int32_t)r, so gcc never keeps its upper half (narrow());
  values loaded from ee_state are assumed narrow only where that pays and
  then checked (EE_NSX guard, ee_bail to the emulator if not);
- FPU clamps dropped on values known finite (finite());
- lwl/lwr-style halves fused into one unaligned access (pair_sems);
- VU0 MAC flags only computed when read before being overwritten;
- a pointer is looked up in the page table once (hosts()): h<n> is the host
  address of r<n>, used by every access through that register until it
  changes. What is mapped is mapped in one piece (RAM, its mirrors, the
  scratchpad), so what holds for one access holds for its neighbours. A
  pointer to anything else (hardware registers) is left to the emulator
  (ee_bail). h29: the stack. Known addresses need no lookup at all.

A call is a direct C call; when the emulator has to go on (quota, syscall,
unknown jump somewhere below), ee_quota is under EE_OUT after it, and the caller
returns at once as well (ee_go, FuncGen.leave).

Usage: python3 -I ee2c.py <elf> <outdir> [--only hex,hex] [--files N]
  --only: these functions and everything they call
  --all-stores: store the dead registers too (without eelive.py)
  --leave: leave the code when ee_leave_now() says so (eecheck.c), to check that it goes on the same
"""
import glob
import os
import re
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from eecfg import Program, load_dyn  # noqa: E402
from eedis import GPR, disasm  # noqa: E402
import eesaved  # noqa: E402

# they read the return address (most of them to note who called them): their callers put it in ee_state
WANTS_RA = {0x003C7E6C, 0x003C7E94, 0x003C7EF4, 0x003C7F1C, 0x004141A0, 0x0057F518}
EMU_OPS = {"syscall", "break", "eret", "tlbr", "tlbwi", "tlbwr", "tlbp", "mtc0", "ei", "di",
           "bc0f", "bc0t", "bc0fl", "bc0tl", "bc2f", "bc2t", "bc2fl", "bc2tl", "tge", "tgeu", "tlt",
           "tltu", "teq", "tne", "tgei", "tgeiu", "tlti", "tltiu", "teqi", "tnei", "bltzal", "bgezal",
           "bltzall", "bgezall", "vcallms", "vcallmsr", "ctc2", "vlqi", "vsqi", "vlqd", "vsqd",
           "vilwr", "viswr", "vrnext", "vrget", "vrinit", "vrxor", "vclip", "?", "plzcw", "pmfhl",
           "pmthl", "pmaddw", "pmsubw", "pmultw", "pdivw", "pmaddh", "phmadh", "pmsubh", "phmsbh",
           "pdivbw", "pmadduw", "pmultuw", "pdivuw", "pmthi", "pmtlo", "pmfhi", "pmflo", "pinth",
           "pinteh", "pexeh", "prevh", "pexch", "pext5", "ppac5", "padsbh", "psllvw", "psrlvw",
           "psravw", "cfc1_0"}


def R(n):
    return "0" if n == 0 else "r%d" % n


def S32(e):
    return "(int64_t)(int32_t)(%s)" % e


class Sem:
    """C for one instruction: code lines, locals read/written, and for
    instructions working on ee_state the locals to store before and reload
    after."""
    __slots__ = ("code", "uses", "defs", "cuses", "cdefs", "emu", "rmw", "mem")

    def __init__(self, code=(), uses=(), defs=(), cuses=(), cdefs=(), emu=False, rmw=()):
        self.rmw = set(rmw)  # locals the code may leave unchanged: must hold the value
        self.code = list(code)
        self.uses = set(u for u in uses if u != "r0")
        self.defs = set(d for d in defs if d != "r0")
        self.cuses = set(u for u in cuses if u != "r0")
        self.cdefs = set(d for d in cdefs if d != "r0")
        self.emu = emu
        self.mem = None  # (base register, offset) of a plain access


def addr(i):
    return "(uint32_t)%s + %du" % (R(i.rs), i.imm & 0xFFFFFFFF) if i.imm else "(uint32_t)%s" % R(i.rs)


MMI3 = {"paddw", "psubw", "pcgtw", "pmaxw", "paddh", "psubh", "pcgth", "pmaxh", "paddb", "psubb",
        "pcgtb", "paddsw", "psubsw", "pextlw", "ppacw", "paddsh", "psubsh", "pextlh", "ppach",
        "pextlb", "ppacb", "pceqw", "pminw", "pceqh", "pminh", "pceqb", "padduw", "pextuw",
        "padduh", "psubuh", "pextuh", "paddub", "psubub", "pextub", "pand", "pxor", "por", "pnor",
        "pcpyld", "pcpyud", "paddsb", "psubsb", "psubuw"}
MMI2OP = {"pcpyh", "pexcw", "pexew", "prot3w", "pabsw", "pabsh"}
MMISH = {"psllh", "psrlh", "psrah", "psllw", "psrlw", "psraw"}
FP3 = {"add.s": "+", "sub.s": "-", "mul.s": "*"}
# VU0 macro ops: name -> (kind, Play! base op, writes ACC, second operand)
# kind: 0 add, 1 sub, 2 mul, 3 madd, 4 msub, 5 max, 6 mini
VBASE = {"add": (0, "ADD"), "sub": (1, "SUB"), "mul": (2, "MUL"), "madd": (3, "MADD"), "msub": (4, "MSUB"),
         "max": (5, "MAX"), "mini": (6, "MINI")}
FLAGS_LIVE = True  # set per function by FuncGen: MAC flags read somewhere in the function


def vop_kind(op):
    if not op.startswith("v"):
        return None
    n = op[1:]
    src = "vec"
    if n.endswith("bc"):
        n, src = n[:-2], "bc"
    elif n in ("addq", "subq", "mulq", "maddq", "msubq", "addaq", "subaq", "mulaq", "maddaq", "msubaq"):
        n, src = n[:-1], "q"
    elif n in ("addi", "subi", "muli", "maddi", "msubi", "maxi", "minii", "addai", "subai", "mulai", "maddai", "msubai"):
        n, src = n[:-1], "i"
    acc = False
    if n not in VBASE and n.endswith("a") and n[:-1] in VBASE:
        n, acc = n[:-1], True
    if n not in VBASE:
        return None
    kind, base = VBASE[n]
    return kind, base + ("A" if acc else ""), acc, src


def clamp_for(base, expand, op):
    """Play!'s operand clamping (VUShared.cpp *_base, compile hints 0)."""
    if op == "vaddi":
        return 0, 0  # ADDi: plain add
    return {"ADD": (1, 0), "SUB": (1, 1), "MUL": (1, 1), "MULA": (1, 0), "MADD": (1, 1 if expand else 0),
            "MADDA": (1, 1)}.get(base, (0, 0))


UPAIR = {"lwl": ("lwr", 3), "lwr": ("lwl", -3), "ldl": ("ldr", 7), "ldr": ("ldl", -7),
         "swl": ("swr", 3), "swr": ("swl", -3), "sdl": ("sdr", 7), "sdr": ("sdl", -7)}


MEM_LOADS = {"lb", "lbu", "lh", "lhu", "lw", "lwu", "ld", "lwl", "lwr", "ldl", "ldr", "lq", "lwc1", "lqc2"}
MEM_STORES = {"sb", "sh", "sw", "sd", "swl", "swr", "sdl", "sdr", "sq", "swc1", "sqc2"}


def pair_ok(i, j, between):
    """lwl/lwr-style halves i then j (same rt, rs, word) can be done as one
    access at i: nothing between changes rs or rt, reads rt (loads) or
    touches memory in a way that could see the difference."""
    if j.op != UPAIR[i.op][0] or j.rs != i.rs or j.rt != i.rt:
        return False
    if ((i.imm - j.imm) & 0xFFFFFFFF) != (UPAIR[i.op][1] & 0xFFFFFFFF):
        return False
    load = i.op[0] == "l"
    if load and (i.rt == i.rs or i.rt == 0):
        return False
    rt, rs = "r%d" % i.rt, "r%d" % i.rs
    for x in between:
        sx = sem(x)
        if sx.emu or x.op in MEM_STORES or (not load and x.op in MEM_LOADS):
            return False
        d = sx.defs | sx.cdefs
        if rt in d or rs in d or (load and rt in sx.uses | sx.cuses):
            return False
    return True


def pair_sems(body):
    """lwl/lwr (ldl/ldr, swl/swr, sdl/sdr) halves of one unaligned access on
    the same register, adjacent or a few instructions apart: one unaligned
    access in the first, nothing in the second."""
    out = [None] * len(body)
    done = set()
    for k, i in enumerate(body):
        if k in done:
            continue
        if i.op in UPAIR:
            for m in range(k + 1, min(k + 6, len(body))):
                if body[m].op in UPAIR and pair_ok(i, body[m], body[k + 1:m]):
                    j = body[m]
                    lo = i if i.op[2] == "r" else j  # lwr/ldr/swr/sdr hold the low address
                    a, rt = addr(lo), R(i.rt)
                    if i.op[0] == "l":
                        e = "(int64_t)(int32_t)ee_ulw" if i.op[1] == "w" else "(int64_t)ee_uld"
                        sm = Sem(["%s = %s(s, %s);" % (rt, e, a)], ["r%d" % i.rs], ["r%d" % i.rt])
                    else:
                        f, c = ("ee_usw", "(uint32_t)") if i.op[1] == "w" else ("ee_usd", "(uint64_t)")
                        sm = Sem(["%s(s, %s, %s%s);" % (f, a, c, rt)], ["r%d" % i.rs, "r%d" % i.rt])
                    sm.mem = (i.rs, simm(lo.imm))
                    out[k] = (i, sm)
                    out[m] = (j, Sem())
                    done.add(m)
                    break
        if out[k] is None:
            out[k] = (i, sem(i))
    return out


# ---- 32-bit values (sign-extended to 64) ---------------------------------
# Compiled game code keeps nearly every integer as a sign-extended 32-bit
# value. A local known to be one ("narrow") is read as (int64_t)(int32_t)r,
# so gcc never keeps or computes its upper half: on the 32-bit Cortex-A9 that
# halves the integer work. Values loaded from ee_state are checked once at the
# load (ee_bail if not narrow: the emulator runs that part).
RD64 = re.compile(r"(?<!\(uint32_t\))(?<!\(int32_t\))\b(r\d+)\b(?!\s*=(?!=))")
NARROW_ALWAYS = {"addiu", "addi", "lui", "andi", "slti", "sltiu", "addu", "add", "subu", "sub", "slt",
                 "sltu", "sll", "srl", "sra", "sllv", "srlv", "srav", "dsra32", "lb", "lbu", "lh", "lhu",
                 "lw", "lwl", "lwr", "mfc1", "cfc1", "mfc0", "mfsa", "mult", "multu", "mult1", "multu1",
                 "madd", "maddu", "madd1", "maddu1", "div", "divu", "div1", "divu1"}
GPRS = frozenset("r%d" % n for n in range(1, 32))
# 64-bit reads that get cheaper when the value is narrow: compares. Other
# 64-bit reads want the full value (sd, dsrl32, 64-bit adds: a loaded value
# reaching one is never assumed narrow).
NARROWABLE = {"slt", "sltu", "slti", "sltiu", "beq", "bne", "beql", "bnel", "blez", "bgtz", "bltz", "bgez",
              "blezl", "bgtzl", "bltzl", "bgezl"}


def transparent(i):
    """(rd, sources, cond) for ops whose result is narrow when the sources
    are (moves, logic, movz/movn): the sources inherit how rd is used."""
    op = i.op
    if op in ("daddu", "dadd") and (i.rt == 0 or i.rs == 0):
        return i.rd, [i.rs or i.rt], []
    if op in ("dsubu", "dsub") and i.rt == 0:
        return i.rd, [i.rs], []
    if op in ("daddiu", "daddi") and i.imm == 0:
        return i.rt, [i.rs], []
    if op in ("and", "or", "xor", "nor"):
        return i.rd, [i.rs, i.rt], []
    if op in ("ori", "xori"):
        return i.rt, [i.rs], []
    if op in ("movz", "movn"):
        return i.rd, [i.rs, i.rd], [i.rt]
    return None
NAR_NOW = frozenset()


def reads64(code):
    """Locals read with their upper half in these C lines."""
    out = set()
    for c in code:
        out.update(RD64.findall(c))
    out.discard("r0")
    return out


def narrowed(c, nar):
    """Read narrow locals as sign-extended 32-bit values."""
    if not nar:
        return c
    return RD64.sub(lambda m: "(int64_t)(int32_t)%s" % m.group(1) if m.group(1) in nar else m.group(0), c)


def nar_step(i, sm, nar):
    defs = (sm.defs | sm.cdefs) & (GPRS | {"hi", "lo", "hi1", "lo1"})
    if not defs:
        return nar
    n = lambda r: r == 0 or "r%d" % r in nar
    op = i.op
    if op in NARROW_ALWAYS:
        keep = True
    elif op in ("ori", "xori"):
        keep = n(i.rs)
    elif op in ("and", "or", "xor", "nor"):
        keep = n(i.rs) and n(i.rt)
    elif op in ("daddu", "dadd"):
        keep = (i.rs == 0 and n(i.rt)) or (i.rt == 0 and n(i.rs))
    elif op in ("dsubu", "dsub"):
        keep = i.rt == 0 and n(i.rs)
    elif op in ("daddiu", "daddi"):
        keep = i.imm == 0 and n(i.rs)
    elif op == "dsrl32":
        keep = i.sa > 0
    elif op == "dsra":
        keep = n(i.rt)
    elif op in ("movz", "movn"):
        keep = n(i.rd) and n(i.rs)
    elif op in ("mfhi", "mflo", "mfhi1", "mflo1"):
        keep = op[2:] in nar
    elif op in ("mthi", "mtlo", "mthi1", "mtlo1"):
        keep = n(i.rs)
    else:
        keep = False
    nar = nar - defs
    if keep and not sm.cdefs:
        nar = nar | defs
    return nar


# ---- clean registers are read from ee_state ------------------------------
# A local holds a GPR/FPR only while it is dirty (written since the last store
# to ee_state). Clean ones are read from ee_state where used: loading every
# live register at entry made gcc spill them to the stack at once in big
# functions (a load plus a store for a value already in memory).
SAVED_ORDER = eesaved.SAVED  # as in struct ee_regs
SAVED = eesaved.SET
STATE = re.compile(r"(?<![\w.>])s(?=->|[,)])")
LAZY = frozenset(["r%d" % n for n in range(1, 32)] + ["f%d" % n for n in range(32)])
RDTOK = re.compile(r"\b([rf]\d+)\b(?!\s*=(?!=))")


def state_expr(r):
    if r[0] == "r":
        return "s->gpr[%s].sd[0]" % r[1:]
    return "ee_f(s->fpr[%s])" % r[1:]


def lazify(c, clean):
    if not clean:
        return c
    return RDTOK.sub(lambda m: state_expr(m.group(1)) if m.group(1) in clean else m.group(0), c)


VFL = re.compile(r"^(ee_vopm?\(.*), 1\);$")


def kill_flags(sms):
    """VU0 MAC flags of an op that the next flag-setting op of the block
    overwrites before any read (cfc2 vi16/vi17, emulator exit): not
    computed. Flags are live at the end of the block."""
    live = True
    for sm in reversed(sms):
        if sm.emu or any("s->mf" in c or "ee_vcallms" in c for c in sm.code):
            live = True
            continue
        for k, c in enumerate(sm.code):
            m = VFL.match(c)
            if m:
                if not live:
                    sm.code[k] = m.group(1) + ", 0);"
                live = False


FREGS = set(["f%d" % n for n in range(32)] + ["facc"])
FIN_OPS = {"add.s", "sub.s", "mul.s", "adda.s", "suba.s", "mula.s", "madd.s", "msub.s", "madda.s",
           "msuba.s", "cvt.s.w", "max.s", "min.s"}


def fin_step(i, sm, fin):
    """FPU values known finite after i. Play! runs the host FPU in round
    toward zero: add/sub/mul/madd of clamped (finite) operands never give
    Inf or NaN (overflow rounds to the largest finite), so they need no
    clamp when used again."""
    defs = (sm.defs | sm.cdefs) & FREGS
    if not defs:
        return fin
    keep = i.op in FIN_OPS or (i.op in ("mov.s", "abs.s", "neg.s") and "f%d" % i.fs in fin)
    fin = fin - defs
    if keep:
        fin |= defs
    return fin


def unclamp(sm, fin):
    """Drop ee_cl() around locals known finite."""
    if not fin or not any("ee_cl(" in c for c in sm.code):
        return sm
    code = []
    for c in sm.code:
        for r in fin:
            c = c.replace("ee_cl(%s)" % r, r)
        code.append(c)
    sm.code = code
    return sm


def simm(x):
    x &= 0xFFFFFFFF
    return x - (1 << 32) if x >> 31 else x


VU0_PROGRAMS = {0x0000, 0x0800, 0x08B0}  # vu0gen.py
HOSTED = (MEM_LOADS | MEM_STORES) - {"lwl", "lwr", "ldl", "ldr", "swl", "swr", "sdl", "sdr"}
MEMCALL = re.compile(r"ee_(lbu|lhu|lw|ld|lq|sb|sh|sw|sd|sq|ulw|uld|usw|usd)\(s, (\(uint32_t\)(?:r\d+|0)(?: \+ \d+u)?)")
RAM_SIZE = 0x02000000
# blocks whose pointers often lead to hardware registers or to the VUs' memory: looked up at each access as
# before (found with EE_SHARE_CHECK, which counts the exits: [BAIL])
MMIO = {0x0051BCF0, 0x0051BD24, 0x0051BD58, 0x0051C92C, 0x0051C960, 0x0051C994, 0x0051C9DC, 0x0051CA10, 0x0051CA44,
        0x005796D8}


def slot_sem(i):
    """The same in a delay slot: no way out from there. After ei, an interrupt that was waiting comes at the end of the slice"""
    return Sem(["s->cop0[12] |= 0x10000u;"]) if i.op == "ei" else sem(i)


def sem(i):
    """Semantics of a non-control instruction."""
    sm = sem0(i)
    if i.op in HOSTED and not sm.emu:
        sm.mem = (i.rs, simm(i.imm))
    return sm


def hosted(code, host):
    """Accesses of these lines through a host address: host(guest address in C) -> C."""
    out = []
    for c in code:
        c = MEMCALL.sub(lambda m: "ee_h%s(%s" % (m.group(1), host(m.group(2))), c)
        c = re.sub(r"ee_f\(ee_hlw\((EE_\w\([^()]*(?:\([^()]*\)[^()]*)*\))\)\)", r"ee_hlf(\1)", c)
        c = re.sub(r"ee_hsw\((.*), ee_b\((f\d+)\)\);$", r"ee_hsf(\1, \2);", c)
        out.append(c)
    return out


def sem0(i):
    op = i.op
    rs, rt, rd = R(i.rs), R(i.rt), R(i.rd)
    ers = "r%d" % i.rs
    ert = "r%d" % i.rt
    erd = "r%d" % i.rd
    w = lambda dst, e, uses: Sem(["%s = %s;" % (dst, e)] if dst != "0" else [], uses, [dst.replace("0", "r0") if dst == "0" else dst])
    if op in ("nop", "sync", "cache", "pref", "vnop", "vwaitq"):
        return Sem()
    if op == "vcallms" and ((i.word >> 6) & 0x7FFF) * 8 in VU0_PROGRAMS:
        return Sem(["ee_vcallms(s, 0x%04xu);" % (((i.word >> 6) & 0x7FFF) * 8)])
    if op == "ctc2" and 0 < i.rd < 16:
        return Sem(["s->vi[%d] = (uint16_t)%s;" % (i.rd, rt)], [ert])
    if op == "di":
        return Sem(["s->cop0[12] &= 0xFFFEFFFFu;"])
    if op == "mtc0" and i.rd == 12:  # EXL stays, as in Play!
        return Sem(["s->cop0[12] = (uint32_t)%s | (s->cop0[12] & 2u);" % rt], [ert] if i.rt else [])
    if op in EMU_OPS or (op == "cfc1" and i.fs != 31) or (op == "cfc2" and i.rd >= 16 and i.rd != 17):
        return Sem(emu=True)
    # ---- integer
    if op in ("addiu", "addi"):
        return w(rt, S32("(uint32_t)%s + %du" % (rs, i.imm & 0xFFFFFFFF)), [ers])
    if op in ("daddiu", "daddi"):
        return w(rt, "(int64_t)((uint64_t)%s + %dull)" % (rs, i.imm & 0xFFFFFFFFFFFFFFFF), [ers])
    if op == "lui":
        return w(rt, S32("0x%08xu" % (i.uimm << 16)), [])
    if op == "andi":
        return w(rt, "(int64_t)((uint32_t)%s & 0x%xu)" % (rs, i.uimm), [ers])
    if op == "ori":
        return w(rt, "%s | 0x%x" % (rs, i.uimm), [ers])
    if op == "xori":
        return w(rt, "%s ^ 0x%x" % (rs, i.uimm), [ers])
    if op == "slti":
        return w(rt, "%s < %dll" % (rs, i.imm), [ers])
    if op == "sltiu":
        return w(rt, "(uint64_t)%s < %dull" % (rs, i.imm & 0xFFFFFFFFFFFFFFFF), [ers])
    if op in ("addu", "add"):
        return w(rd, S32("(uint32_t)%s + (uint32_t)%s" % (rs, rt)), [ers, ert])
    if op in ("subu", "sub"):
        return w(rd, S32("(uint32_t)%s - (uint32_t)%s" % (rs, rt)), [ers, ert])
    if op in ("daddu", "dadd"):
        return w(rd, "(int64_t)((uint64_t)%s + (uint64_t)%s)" % (rs, rt), [ers, ert])
    if op in ("dsubu", "dsub"):
        return w(rd, "(int64_t)((uint64_t)%s - (uint64_t)%s)" % (rs, rt), [ers, ert])
    if op in ("and", "or", "xor"):
        return w(rd, "%s %s %s" % (rs, {"and": "&", "or": "|", "xor": "^"}[op], rt), [ers, ert])
    if op == "nor":
        return w(rd, "~(%s | %s)" % (rs, rt), [ers, ert])
    if op == "slt":
        return w(rd, "%s < %s" % (rs, rt), [ers, ert])
    if op == "sltu":
        return w(rd, "(uint64_t)%s < (uint64_t)%s" % (rs, rt), [ers, ert])
    if op == "sll":
        return w(rd, S32("(uint32_t)%s << %d" % (rt, i.sa)), [ert])
    if op == "srl":
        return w(rd, S32("(uint32_t)%s >> %d" % (rt, i.sa)), [ert])
    if op == "sra":
        return w(rd, "(int64_t)((int32_t)%s >> %d)" % (rt, i.sa), [ert])
    if op == "sllv":
        return w(rd, S32("(uint32_t)%s << ((uint32_t)%s & 31)" % (rt, rs)), [ers, ert])
    if op == "srlv":
        return w(rd, S32("(uint32_t)%s >> ((uint32_t)%s & 31)" % (rt, rs)), [ers, ert])
    if op == "srav":
        return w(rd, "(int64_t)((int32_t)%s >> ((uint32_t)%s & 31))" % (rt, rs), [ers, ert])
    if op in ("dsll", "dsll32"):
        return w(rd, "(int64_t)((uint64_t)%s << %d)" % (rt, i.sa + (32 if op == "dsll32" else 0)), [ert])
    if op in ("dsrl", "dsrl32"):
        return w(rd, "(int64_t)((uint64_t)%s >> %d)" % (rt, i.sa + (32 if op == "dsrl32" else 0)), [ert])
    if op in ("dsra", "dsra32"):
        return w(rd, "%s >> %d" % (rt, i.sa + (32 if op == "dsra32" else 0)), [ert])
    if op == "dsllv":
        return w(rd, "(int64_t)((uint64_t)%s << ((uint32_t)%s & 63))" % (rt, rs), [ers, ert])
    if op == "dsrlv":
        return w(rd, "(int64_t)((uint64_t)%s >> ((uint32_t)%s & 63))" % (rt, rs), [ers, ert])
    if op == "dsrav":
        return w(rd, "%s >> ((uint32_t)%s & 63)" % (rt, rs), [ers, ert])
    if op in ("movz", "movn"):
        if rd == "0":
            return Sem()
        return Sem(["if(%s %s 0) %s = %s;" % (rt, "==" if op == "movz" else "!=", rd, rs)], [ers, ert, erd], [erd],
                   rmw=[erd])
    if op in ("mfhi", "mflo", "mfhi1", "mflo1"):
        return w(rd, op[2:], [op[2:]])
    if op in ("mthi", "mtlo", "mthi1", "mtlo1"):
        return Sem(["%s = %s;" % (op[2:], rs)], [ers], [op[2:]])
    if op in ("mult", "multu", "mult1", "multu1"):
        u = "1" if op.endswith("1") else ""
        if op.startswith("multu"):
            e = "uint64_t p = (uint64_t)(uint32_t)%s * (uint32_t)%s; lo%s = (int32_t)(uint32_t)p; hi%s = (int32_t)(uint32_t)(p >> 32);" % (rs, rt, u, u)
        else:
            e = "int64_t p = (int64_t)(int32_t)%s * (int32_t)%s; lo%s = (int32_t)p; hi%s = (int32_t)(p >> 32);" % (rs, rt, u, u)
        code = ["{ %s }" % e]
        defs = ["lo" + u, "hi" + u]
        if rd != "0":
            code.append("%s = lo%s;" % (rd, u))
            defs.append(erd)
        return Sem(code, [ers, ert], defs)
    if op in ("madd", "maddu", "madd1", "maddu1"):
        u = "1" if op.endswith("1") else ""
        if op.startswith("maddu"):
            prod = "(uint64_t)(uint32_t)%s * (uint32_t)%s" % (rs, rt)
        else:
            prod = "(uint64_t)((int64_t)(int32_t)%s * (int32_t)%s)" % (rs, rt)
        e = "uint64_t a = ((uint64_t)(uint32_t)hi%s << 32 | (uint32_t)lo%s) + %s; lo%s = (int32_t)(uint32_t)a; hi%s = (int32_t)(uint32_t)(a >> 32);" % (u, u, prod, u, u)
        code = ["{ %s }" % e]
        defs = ["lo" + u, "hi" + u]
        if rd != "0":
            code.append("%s = lo%s;" % (rd, u))
            defs.append(erd)
        return Sem(code, [ers, ert, "lo" + u, "hi" + u], defs)
    if op in ("div", "divu", "div1", "divu1"):
        u = "1" if op.endswith("1") else ""
        f = "ee_divu" if op.startswith("divu") else "ee_div"
        return Sem(["%s((int32_t)%s, (int32_t)%s, &lo%s, &hi%s);" % (f, rs, rt, u, u)], [ers, ert], ["lo" + u, "hi" + u])
    if op == "mfc0":
        # as Play! (COP_SCU.cpp): Count goes up by one at each read
        if i.rd == 25:
            src = "s->pccr" if not i.word & 1 else "s->pcr[%d]" % ((i.word >> 1) & 1)
            return w(rt, "(int64_t)(int32_t)%s" % src, [])
        if i.rd == 9:
            code = ["s->cop0[9]++;"]
            if rt != "0":
                code.append("%s = (int64_t)(int32_t)s->cop0[9];" % rt)
            return Sem(code, [], [ert])
        return w(rt, "(int64_t)(int32_t)s->cop0[%d]" % i.rd, [])
    if op == "mfsa":
        return w(rd, "(int64_t)(s->sa >> 3)", [])
    if op == "mtsa":
        return Sem(["s->sa = ((uint32_t)%s & 15) << 3;" % rs], [ers])
    if op == "mtsab":
        return Sem(["s->sa = (((uint32_t)%s & 15) ^ %d) << 3;" % (rs, i.imm & 15)], [ers])
    if op == "mtsah":
        return Sem(["s->sa = (((uint32_t)%s & 7) ^ %d) << 4;" % (rs, i.imm & 7)], [ers])
    # ---- memory
    a = addr(i)
    if op in ("lb", "lbu", "lh", "lhu", "lw", "lwu", "ld"):
        f = {"lb": "(int64_t)(int8_t)ee_lbu", "lbu": "(int64_t)ee_lbu", "lh": "(int64_t)(int16_t)ee_lhu",
             "lhu": "(int64_t)ee_lhu", "lw": "(int64_t)(int32_t)ee_lw", "lwu": "(int64_t)ee_lw",
             "ld": "(int64_t)ee_ld"}[op]
        if rt == "0":
            return Sem(["(void)%s(s, %s);" % (f.split(")")[-1], a)], [ers])
        return Sem(["%s = %s(s, %s);" % (rt, f, a)], [ers], [ert])
    if op in ("lwl", "lwr", "ldl", "ldr"):
        if rt == "0":
            return Sem(["(void)ee_lw(s, (%s) & ~3u);" % a], [ers])
        cast = "(uint32_t)" if op in ("lwl", "lwr") else ""
        return Sem(["%s = ee_%s(s, %s, %s%s);" % (rt, op, a, cast, rt)], [ers, ert], [ert])
    if op in ("sb", "sh", "sw", "sd"):
        cast = "(uint64_t)" if op == "sd" else "(uint32_t)"
        return Sem(["ee_%s(s, %s, %s%s);" % (op, a, cast, rt)], [ers, ert])
    if op in ("swl", "swr", "sdl", "sdr"):
        return Sem(["ee_%s(s, %s, %s);" % (op, a, rt)], [ers, ert])
    if op == "lq":
        if rt == "0":
            return Sem(["{ ee_q t; ee_lq(s, %s, &t); }" % a], [ers])
        return Sem(["ee_lq(s, %s, &s->gpr[%d]);" % (a, i.rt)], [ers], cdefs=[ert])
    if op == "sq":
        if rt == "0":
            return Sem(["{ ee_q z = {{0, 0}}; ee_sq(s, %s, &z); }" % a], [ers])
        return Sem(["ee_sq(s, %s, &s->gpr[%d]);" % (a, i.rt)], [ers], cuses=[ert])
    if op == "lwc1":
        return Sem(["f%d = ee_f(ee_lw(s, %s));" % (i.ft, a)], [ers], ["f%d" % i.ft])
    if op == "swc1":
        return Sem(["ee_sw(s, %s, ee_b(f%d));" % (a, i.ft)], [ers, "f%d" % i.ft])
    if op == "lqc2":
        dst = "&s->vf[%d]" % i.ft if i.ft else "&s->vf[32]"
        return Sem(["ee_lq(s, %s, %s);" % (a, dst)], [ers])
    if op == "sqc2":
        return Sem(["ee_sq(s, %s, &s->vf[%d]);" % (a, i.ft)], [ers])
    # ---- FPU
    fs, ft, fd = "f%d" % i.fs, "f%d" % i.ft, "f%d" % i.fd
    if op == "mfc1":
        return w(rt, "(int64_t)(int32_t)ee_b(%s)" % fs, [fs])
    if op == "mtc1":
        return Sem(["%s = ee_f((uint32_t)%s);" % (fs, rt)], [ers.replace("r%d" % i.rs, ert)], [fs]) if False else \
            Sem(["%s = ee_f((uint32_t)%s);" % (fs, rt)], [ert], [fs])
    if op == "cfc1":
        return w(rt, "(int64_t)(int32_t)((s->fcsr & ~0x800000u) | ((uint32_t)fcc << 23))", ["fcc"])
    if op == "ctc1":
        if i.fs != 31:
            return Sem()
        return Sem(["s->fcsr = (uint32_t)%s; fcc = ((uint32_t)%s >> 23) & 1;" % (rt, rt)], [ert], ["fcc"])
    if op in FP3:
        return Sem(["%s = ee_cl(%s) %s ee_cl(%s);" % (fd, fs, FP3[op], ft)], [fs, ft], [fd])
    if op == "div.s":
        return Sem(["%s = ee_fdiv(%s, %s);" % (fd, fs, ft)], [fs, ft], [fd])
    if op == "sqrt.s":
        return Sem(["%s = ee_fsqrt(%s);" % (fd, ft)], [ft], [fd])
    if op == "rsqrt.s":
        return Sem(["%s = ee_frsqrt(%s, %s);" % (fd, fs, ft)], [fs, ft], [fd])
    if op == "abs.s":
        return Sem(["%s = ee_f(ee_b(%s) & 0x7FFFFFFFu);" % (fd, fs)], [fs], [fd])
    if op == "neg.s":
        return Sem(["%s = ee_f(ee_b(%s) ^ 0x80000000u);" % (fd, fs)], [fs], [fd])
    if op == "mov.s":
        return Sem(["%s = %s;" % (fd, fs)], [fs], [fd])
    if op in ("adda.s", "suba.s", "mula.s"):
        return Sem(["facc = ee_cl(%s) %s ee_cl(%s);" % (fs, FP3[op.replace("a.s", ".s")], ft)], [fs, ft], ["facc"])
    if op in ("madd.s", "msub.s", "madda.s", "msuba.s"):
        dst = "facc" if op.endswith("a.s") else fd
        sign = "+" if op.startswith("madd") else "-"
        return Sem(["%s = ee_cl(facc) %s ee_cl(%s) * ee_cl(%s);" % (dst, sign, fs, ft)], [fs, ft, "facc"], [dst])
    if op == "cvt.w.s":
        return Sem(["%s = ee_cvtwf(%s);" % (fd, fs)], [fs], [fd])
    if op == "cvt.s.w":
        return Sem(["%s = (float)(int32_t)ee_b(%s);" % (fd, fs)], [fs], [fd])
    if op in ("max.s", "min.s"):
        return Sem(["%s = ee_f%s(%s, %s);" % (fd, op[:3], fs, ft)], [fs, ft], [fd])
    if op == "c.f.s":
        return Sem(["fcc = 0;"], [], ["fcc"])
    if op in ("c.eq.s", "c.lt.s", "c.le.s"):
        c = {"c.eq.s": "==", "c.lt.s": "<", "c.le.s": "<="}[op]
        return Sem(["fcc = ee_cl(%s) %s ee_cl(%s);" % (fs, c, ft)], [fs, ft], ["fcc"])
    # ---- MMI (on ee_state)
    if op in MMI3:
        if rd == "0":
            return Sem()
        return Sem(["ee_%s(&s->gpr[%d], &s->gpr[%d], &s->gpr[%d]);" % (op, i.rd, i.rs, i.rt)],
                   cuses=[ers, ert], cdefs=[erd])
    if op in MMI2OP:
        if rd == "0":
            return Sem()
        return Sem(["ee_%s(&s->gpr[%d], &s->gpr[%d]);" % (op, i.rd, i.rt)], cuses=[ert], cdefs=[erd])
    if op in MMISH:
        if rd == "0":
            return Sem()
        return Sem(["ee_%s(&s->gpr[%d], &s->gpr[%d], %d);" % (op, i.rd, i.rt, i.sa)], cuses=[ert], cdefs=[erd])
    if op == "qfsrv":
        if rd == "0":
            return Sem()
        return Sem(["ee_qfsrv(&s->gpr[%d], &s->gpr[%d], &s->gpr[%d], s->sa);" % (i.rd, i.rs, i.rt)],
                   cuses=[ers, ert], cdefs=[erd])
    if op == "pmulth":
        dst = "&s->gpr[%d]" % i.rd if i.rd else "&(ee_q){{0, 0}}"
        return Sem(["ee_pmulth(s, %s, &s->gpr[%d], &s->gpr[%d], &lo, &hi, &lo1, &hi1);" % (dst, i.rs, i.rt)],
                   cuses=[ers, ert], cdefs=[erd], defs=["lo", "hi", "lo1", "hi1"])
    # ---- COP2 (VU0 macro mode, on ee_state)
    if op == "qmfc2":
        if rt == "0":
            return Sem()
        return Sem(["s->gpr[%d] = s->vf[%d];" % (i.rt, i.rd)], cdefs=[ert])
    if op == "qmtc2":
        if i.rd == 0:
            return Sem()
        return Sem(["s->vf[%d] = s->gpr[%d];" % (i.rd, i.rt)], cuses=[ert])
    if op == "cfc2":
        if i.rd == 17:
            return w(rt, "(int64_t)s->mf", [])
        return w(rt, "(int64_t)(int32_t)(uint32_t)(uint16_t)s->vi[%d]" % i.rd, [])
    vf = lambda n: "&s->vf[%d]" % n
    vd = lambda n: "&s->vf[%d]" % (n if n else 32)  # writes to vf0 go to a scratch slot, as in Play!
    m = i.dest
    fl = 1 if FLAGS_LIVE else 0
    vop = vop_kind(op)
    if vop is not None:
        kind, base, acc, src = vop
        cfs, cft = clamp_for(base, src != "vec", op)
        dst = "&s->vacc" if acc else vd(i.fd)
        flags = fl if kind not in (5, 6) else 0
        if op == "vaddbc" and i.fd != 0 and i.ft == 0 and i.bc != 3:
            # Play!: a move (no clamping), flags from the destination
            code = ["ee_vwrite(%s, s->vf[%d].f, %d);" % (vd(i.fd), i.fs, m)]
            if fl:
                code.append("ee_vflags(s, %s, %d);" % (vd(i.fd), m))
            return Sem(code)
        if op == "vsub" and i.fs == i.ft:
            # Play!: clears the destination (no NaN from inf - inf)
            code = ["{ static const float z[4]; ee_vwrite(%s, z, %d); }" % (vd(i.fd), m)]
            if fl:
                code.append("ee_vflags(s, %s, %d);" % (vd(i.fd), m))
            return Sem(code)
        if src == "vec":
            b_, bc, sc = vf(i.ft), -1, "0"
        elif src == "bc":
            b_, bc, sc = vf(i.ft), i.bc, "0"
        else:
            b_, bc, sc = vf(0), 4, "ee_f(s->%s)" % src
        return Sem(["ee_vop(s, %s, %d, %d, %s, %s, %d, %s, %d, %d, %d);" % (
            dst, kind, m, vf(i.fs), b_, bc, sc, cfs, cft, flags)])
    if op == "vopmula":
        return Sem(["{ ee_q* a = &s->vacc; const ee_q *x = &s->vf[%d], *y = &s->vf[%d]; float r[3] = {x->f[1] * y->f[2], x->f[2] * y->f[0], x->f[0] * y->f[1]}; a->f[0] = r[0]; a->f[1] = r[1]; a->f[2] = r[2]; }" % (i.fs, i.ft)])
    if op == "vopmsub":
        return Sem(["ee_vopm(s, %s, 1, %d, %s, %s, %d);" % (vd(i.fd) if i.fd else "&(ee_q){{0, 0}}", m, vf(i.fs), vf(i.ft), fl)])
    if op.startswith("vitof") or op.startswith("vftoi"):
        frac = int(op[5:])
        if i.ft == 0:
            return Sem()
        return Sem(["ee_v%s(%s, %s, %d, %d);" % (op[1:5], vd(i.ft), vf(i.fs), m, frac)])
    if op == "vabs":
        return Sem(["{ float r[4]; for(int k = 0; k < 4; k++) r[k] = ee_f(s->vf[%d].w[k] & 0x7FFFFFFFu); ee_vwrite(%s, r, %d); }" % (i.fs, vd(i.ft), m)])
    if op == "vmove":
        return Sem(["ee_vwrite(%s, s->vf[%d].f, %d);" % (vd(i.ft), i.fs, m)])
    if op == "vmr32":
        return Sem(["{ float r[4] = {s->vf[%d].f[1], s->vf[%d].f[2], s->vf[%d].f[3], s->vf[%d].f[0]}; ee_vwrite(%s, r, %d); }" % (
            i.fs, i.fs, i.fs, i.fs, vd(i.ft), m)])
    if op in ("vdiv", "vrsqrt"):
        fsf, ftf = (i.word >> 21) & 3, (i.word >> 23) & 3
        f = "ee_vdivq" if op == "vdiv" else "ee_vrsqrtq"
        return Sem(["s->q = %s(s, s->vf[%d].f[%d], s->vf[%d].f[%d]);" % (f, i.fs, fsf, i.ft, ftf)])
    if op == "vsqrt":
        ftf = (i.word >> 23) & 3
        return Sem(["s->q = ee_vsqrtq(s, s->vf[%d].f[%d]);" % (i.ft, ftf)])
    if op in ("viadd", "visub", "viand", "vior"):
        c = {"viadd": "+", "visub": "-", "viand": "&", "vior": "|"}[op]
        if i.sa == 0:
            return Sem()
        return Sem(["s->vi[%d] = (uint16_t)(s->vi[%d] %s s->vi[%d]);" % (i.sa, i.rd, c, i.rt)])
    if op == "viaddi":
        imm5 = i.sa - 32 if i.sa & 16 else i.sa
        if i.rt == 0:
            return Sem()
        return Sem(["s->vi[%d] = (uint16_t)(s->vi[%d] + %d);" % (i.rt, i.rd, imm5)])
    if op == "vmtir":
        fsf = (i.word >> 21) & 3
        return Sem(["s->vi[%d] = (uint16_t)s->vf[%d].w[%d];" % (i.rt, i.fs, fsf)]) if i.rt else Sem()
    if op == "vmfir":
        return Sem(["for(int k = 0; k < 4; k++) if(EE_VD(%d, k)) %s->sw[k] = (int16_t)s->vi[%d];" % (m, vd(i.ft), i.rd)])
    return Sem(emu=True)


# ---- per-function generation ---------------------------------------------------

class FuncGen:
    """Registers that a function has to give back (s0-s7, fp, ra, f20-f31; eesaved.py) are in C variables from one end to
    the other: self.res. They are never in ee_state while the code runs, nor put in the frame and taken back: whoever
    leaves in the middle notes what they hold and where the frame has room for those of the caller (self.leave())."""
    lives = None  # eelive.Live
    truth = None  # eenarrow.Truth
    byreg = {}     # function: which of a0, a1, a2 it gets in processor registers, not in ee_state (conventions())
    gives = set()  # functions that give v0 back in a register, not in ee_state
    LEAVE = False  # --leave: for the check, code that leaves at any place where it can go on

    def xf(self, d, sm, pc):
        """Dirty registers after an instruction: only those that still matter"""
        d = xfer(d, sm) - self.res
        return d if self.alive is None else d & self.alive[pc]

    def put_at(self, x):
        """Registers that whoever comes to x is sure to have put in ee_state (for the checks)"""
        from eelive import FULL, PART, names
        m = self.lives.block_in.get((self.f.entry, x), 0)
        return names((m | m >> PART if x == self.f.entry else m) & FULL)

    def linked(self, dirty, link, pc):
        d = (dirty | {link}) - self.res - {"r0"}
        return d if self.alive is None else d & self.alive[pc]

    def on_edge(self, dirty, dst):
        return dirty if self.alive is None else dirty & self.alive_at[dst]

    def pass_args(self, g, dirty):
        """(the arguments in C for a call of g (None: anything), what is left to be put in ee_state)"""
        regs = self.byreg.get(g, ("r4",))
        return "".join(", " + ("(uint32_t)" + r if r in dirty else "s->gpr[%s].w[0]" % r[1:]) for r in regs), dirty - set(regs)

    def dead(self, term, ind, keep_ra=False, apart=()):
        """For the check by poisoning: the temporaries that are dead at this call or return, and all the registers that
        ee_state does not hold (self.res of each function)"""
        if self.alive is None:
            return []
        live = self.alive[term.pc + 4] - SAVED - set(apart) | ({"r31"} if keep_ra else set())
        g = sum(1 << n for n in range(1, 32) if "r%d" % n not in live)
        fp = sum(1 << n for n in range(32) if "f%d" % n not in live)
        x = sum(1 << k for k, n in enumerate(("hi", "lo", "hi1", "lo1", "facc", "fcc")) if n not in live)
        return [ind + "EE_DEAD(0x%08Xu, 0x%08Xu, %d);" % (g, fp, x)]

    # ---- registers to give back
    def res_uses(self, i, sm):
        """(read, written) by an instruction, among self.res"""
        if i.op in ("ei", "di", "break", "eret"):
            return frozenset(), frozenset()
        if sm.emu:
            r = (i.rt,) if i.op in ("cfc1", "cfc2", "ctc1", "ctc2", "mfc0", "mtc0") else (i.rs, i.rt, i.rd)
            if i.op in ("cfc1", "cfc2", "mfc0"):
                return frozenset(), frozenset("r%d" % n for n in r) & self.res
            return frozenset("r%d" % n for n in r) & self.res, frozenset()
        return (sm.uses | sm.cuses | sm.rmw) & self.res, (sm.defs | sm.cdefs) & self.res

    def res_live(self, order, blocks, sems):
        """self.need[pc]: those of self.res whose value is read later, before the instruction"""
        def run(s0, rec=None):
            b = blocks[s0]
            body, term, ds = sems[s0]
            out = [need.get(x, frozenset()) for x in b.succ]
            live = other = frozenset().union(*out) if out else self.res if b.kind == "stop" else frozenset()
            if term is not None:
                u, d = self.res_uses(*ds)
                if term.is_branch and term.likely:
                    live, other = out[0], out[1]
                live = live - d | u
                if term.is_branch and term.likely:
                    live |= other
                if rec is not None:
                    rec[ds[0].pc] = live
                if term.op in ("jal", "jalr"):
                    live -= {"r31" if term.op == "jal" else "r%d" % term.rd}
                if b.kind != "ret":
                    live |= self.term_uses(term) & self.res
                if rec is not None:
                    rec[term.pc] = live
            for i, sm in reversed(body):
                u, d = self.res_uses(i, sm)
                live = live - d | u
                if rec is not None:
                    rec[i.pc] = live
            return live
        need = {x: frozenset() for x in order}
        changed = True
        while changed:
            changed = False
            for s0 in reversed(order):
                v = run(s0)
                if v != need[s0]:
                    need[s0] = v
                    changed = True
        for s0 in order:
            run(s0, need)
        self.need = need

    def noted(self, pc):
        """Those that have to be noted when the function is left at pc: the others are dead, or the caller's"""
        st = self.sv.at.get(pc)
        if st is None:
            return frozenset()
        return frozenset(r for r in self.need.get(pc, ()) if not (st[1][r][0] and st[1][r][1] is None))

    def frame(self, pc):
        """The ee_frame of this place: its name in C"""
        sp, st = self.sv.at.get(pc) or (0, {})
        lst = [(r, st[r]) for r in SAVED_ORDER if r in st and st[r][1] is not None]
        d = (sum(1 << SAVED_ORDER.index(r) for r, _ in lst), sum(1 << SAVED_ORDER.index(r) for r, v in lst if v[2]), -sp,
             tuple(v[1] for _, v in lst))
        if d == (0, 0, 0, ()):
            return None
        assert all(-32768 <= x < 32768 for x in d[3])
        return "D_%08X_%d" % (self.f.entry, self.frames.setdefault(d, len(self.frames)))

    def leave(self, pc, dirty, expr, ind, call=False):
        """Leaves the function: the emulator, or this function later on, goes on at pc. expr: the call that says so; call: the
        function that it calls has left, and it had to come back at pc"""
        o = self.sync(dirty, ind)
        live, d = self.noted(pc) - ({"r31"} if call else set()), self.frame(pc)
        if not call:
            o.append(ind + expr + ";")
        if not call and not live and d is None:
            o.append(ind + self.gone())
            return o
        key = live, live & NAR_NOW, d, call
        n = self.exits.setdefault(key, len(self.exits))
        if call:
            o.append(ind + "ra = 0x%08Xu;" % pc)
        o.append(ind + "goto X_%d;" % n)
        return o

    def gone(self):
        return "return 0;" if self.f.entry in self.gives else "return;"

    def leaves(self):
        """The ways out, each once"""
        o = []
        for (live, nar, d, call), n in self.exits.items():
            o.append("X_%d:" % n)
            o.append("\t{")
            o.append("\t\tstruct ee_left* e = ee_lefts++;")
            o.append("\t\te->d = &%s;" % (d or "ee_no_frame"))
            o.append("\t\te->live = 0x%Xu;" % sum(1 << SAVED_ORDER.index(r) for r in live | ({"r31"} if call else set())))
            if call:
                o.append("\t\te->v.r[9] = ra;")
            for r in sorted(live, key=reg_key):
                k = SAVED_ORDER.index(r)
                o.append("\t\te->v.f[%d] = ee_b(%s);" % (k - 10, r) if k >= 10 else
                         "\t\te->v.r[%d] = (uint64_t)%s%s;" % (k, "(int64_t)(int32_t)" if r in nar else "", r))
            o.append("\t\t" + self.gone())
            o.append("\t}")
        return o

    def given_back(self, body):
        """The body without what puts the registers of the caller in the frame, and takes them back"""
        out = []
        for i, sm in body:
            s = self.sv.saves.get(i.pc)
            if s is None:
                out.append((i, sm))
                continue
            way, r, _, op = s
            new = Sem()
            if op in ("sq", "lq"):  # 128 bits: the upper half is in ee_state, always
                a = "(uint32_t)%s + %du" % (R(i.rs), (i.imm + 8) & 0xFFFFFFFF)
                new = Sem(["ee_sd(s, %s, s->gpr[%s].d[1]);" % (a, r[1:]) if op == "sq" else "s->gpr[%s].d[1] = ee_ld(s, %s);" % (r[1:], a)], ["r%d" % i.rs])
                new.mem = i.rs, simm(i.imm) + 8
            out.append((i, new))
        return out

    def __init__(self, prog, f, known):
        self.p = prog
        self.f = f
        self.known = known
        self.out = []
        self.sv = eesaved.Saved(sys.modules[__name__], prog, f)
        assert not self.sv.bad and not self.sv.sp_bad, "%08X" % f.entry
        self.res = frozenset()
        self.args = self.byreg.get(f.entry, ())
        self.exits, self.frames = {}, {}
        self.alive = self.alive_at = None
        if self.lives:
            from eelive import everything, names
            self.alive = self.lives.after(f)
            self.alive_at = {b: frozenset(names(everything(self.lives.block_in.get((f.entry, b), 0)))) for b in f.blocks}

    def block_insns(self, b):
        """Instructions of a block: body list, terminator (or None), delay slot."""
        p = self.p
        last = p.insn(b.end)
        if b.kind in ("branch", "call", "callr", "ret", "jtab", "tail", "dyn", "jump"):
            body = [p.insn(a) for a in range(b.start, b.end - 4, 4)]
            return body, p.insn(b.end - 4), last
        return [p.insn(a) for a in range(b.start, b.end + 4, 4)], None, None

    def hiuse(self, order, blocks, sems):
        """Backward may-analysis: locals whose value reaches a narrowable
        64-bit read (NR) or a read that wants all 64 bits (FR), through
        register moves. Values do not flow through calls or exits."""
        def step(i, sm, nr, fr):
            tr = transparent(i)
            if tr is not None:
                rd = "r%d" % tr[0]
                a, b = rd in nr, rd in fr
                nr, fr = nr - {rd}, fr - {rd}
                for x in tr[1]:
                    if x:
                        if a:
                            nr = nr | {"r%d" % x}
                        if b:
                            fr = fr | {"r%d" % x}
                nr = nr | {"r%d" % x for x in tr[2] if x}
                return nr, fr
            defs = (sm.defs | sm.cdefs) & GPRS
            nr, fr = nr - defs, fr - defs
            rd = reads64(sm.code) & GPRS
            fr = fr | (sm.cuses & GPRS)
            if i.op in NARROWABLE:
                nr = nr | rd
            else:
                fr = fr | rd
            return nr, fr

        def run(s0, nr, fr):
            body, term, ds = sems[s0]
            k = next((n for n, (i, sm) in enumerate(body) if sm.emu), None)
            if k is not None:
                nr, fr = frozenset(), frozenset()
                body = body[:k]
            else:
                if blocks[s0].kind in ("call", "callr", "syscall"):
                    nr, fr = frozenset(), frozenset()
                if ds is not None and not ds[1].emu:
                    nr, fr = step(ds[0], ds[1], nr, fr)
                if term is not None:
                    if term.op in ("jal", "jalr"):
                        link = "r31" if term.op == "jal" else "r%d" % term.rd
                        nr, fr = nr - {link}, fr - {link}
                    if term.is_branch:
                        rd = reads64([branch_cond(term)]) & GPRS
                        nr = nr | rd
            for i, sm in reversed(body):
                nr, fr = step(i, sm, nr, fr)
            return nr, fr
        NR, FR = {}, {}
        changed = True
        while changed:
            changed = False
            for s0 in reversed(order):
                b = blocks[s0]
                nr, fr = frozenset(), frozenset()
                for x in b.succ:
                    nr = nr | NR.get(x, frozenset())
                    fr = fr | FR.get(x, frozenset())
                a, c = run(s0, nr, fr)
                if NR.get(s0) != a or FR.get(s0) != c:
                    NR[s0], FR[s0] = a, c
                    changed = True
        return NR, FR

    def narrow(self, order, blocks, sems, resume, entry):
        """Forward must-analysis of narrow locals (nar_step). At loads from
        ee_state (entry, resume points, after calls) a local is assumed
        narrow, and checked (guard), when its value reaches a narrowable
        64-bit read and no full one. Rewrites the semantics; keeps the sets
        the emitter needs."""
        NR, FR = self.hiuse(order, blocks, sems)
        # locals that get a 64-bit value somewhere in the function (64-bit
        # counters, packed pairs): never assumed narrow. Restores of saved
        # registers (ld/lq from the stack) do not count.
        wide = set()
        for s0 in order:
            body, term, ds = sems[s0]
            for i, sm in body + ([ds] if ds else []):
                if i.op in ("ld", "lq", "ldl", "ldr") and i.rs == 29:
                    continue
                d = (sm.defs | sm.cdefs) & GPRS
                wide |= d - nar_step(i, sm, GPRS)
        for x, g in LEFTOVERS.items():
            if x in blocks:
                wide |= g & GPRS
        self.G = {x: frozenset((NR.get(x, frozenset()) - FR.get(x, frozenset()) - wide) & GPRS)
                  for x in set(resume) | {entry}}
        # what is true anyway (eenarrow.py): nothing to check
        self.T = self.truth.known(self.f) if self.truth else {}
        for x in self.G:
            self.G[x] = self.G[x] | self.T.get(x, frozenset())
        at, end, after = {}, {}, {}

        def run(s0, nar, rewrite):
            body, term, ds = sems[s0]
            for i, sm in body:
                if rewrite:
                    at[i.pc] = nar
                    sm.code = [narrowed(c, nar) for c in sm.code]
                if sm.emu:
                    return None
                nar = nar_step(i, sm, nar)
            if rewrite:
                end[s0] = nar
            if ds is not None:
                if rewrite:
                    ds[1].code = [narrowed(c, nar) for c in ds[1].code]
                if ds[1].emu:
                    return nar
                if term is not None and term.op in ("jal", "jalr"):
                    link = "r31" if term.op == "jal" else "r%d" % term.rd
                    if link != "r0":
                        nar = nar | {link}
                n0 = nar
                nar = nar_step(ds[0], ds[1], nar)
                if rewrite:
                    after[s0] = nar
                if term is not None and term.is_branch and term.likely:
                    nar = nar & n0  # the not-taken side skips the slot
            return nar
        preds = {x: [] for x in order}
        for s0 in order:
            b = blocks[s0]
            if b.kind in ("call", "callr", "syscall"):
                continue
            for x in b.succ:
                if x in preds:
                    preds[x].append(s0)
        nin, out = {}, {}
        work = list(order)
        while work:
            s0 = work.pop(0)
            ins = [out[x] for x in preds[s0] if out.get(x) is not None]
            if s0 in self.G:
                ins.append(self.G[s0])
            fi = frozenset.intersection(*ins) if ins else frozenset()
            if nin.get(s0) == fi and s0 in out:
                continue
            nin[s0] = fi
            o = run(s0, fi, False)
            o = frozenset(o) if o is not None else None
            if out.get(s0, "x") != o:
                out[s0] = o
                for x in blocks[s0].succ:
                    if x in preds and s0 in preds[x] and x not in work:
                        work.append(x)
        for s0 in order:
            run(s0, nin.get(s0, frozenset()), True)
        self.nar_at, self.nar_end, self.nar_after = at, end, after
        # locals that only ever hold 32-bit numbers: int32_t, or gcc keeps the upper half up to date in loops
        no = set()
        for s0 in order:
            live = self.LIN.get(s0, set()) & (self.din.get(s0, set()) | self.res)
            no |= live - nin.get(s0, frozenset())
            if s0 in self.G and s0 != entry:  # not sure: if the check fails they have to be put back as they were
                no |= live & self.res & self.G[s0] - self.T.get(s0, frozenset())
            body, term, ds = sems[s0]
            nar = nin.get(s0, frozenset())
            for i, sm in body + ([ds] if ds else []):
                nar = nar_step(i, sm, nar)
                no |= (sm.defs | sm.cdefs) - nar
                if term is not None and i.pc == term.pc - 4 and term.op in ("jal", "jalr"):
                    nar = nar | {"r31" if term.op == "jal" else "r%d" % term.rd}
        self.i32 = GPRS - no

    def guard(self, pc, ind, x=None, after=None, dirty=frozenset()):
        """Check that the registers assumed narrow here (from ee_state) are. after: what is known when a call returns, for
        those that it does not change (self.res); dirty: not in ee_state"""
        x = pc if x is None else x
        true = self.T.get(x, frozenset())
        g = (self.G.get(x, frozenset()) & self.LIN.get(x, set())) - true
        if self.alive is not None:  # whatever the others hold, nobody reads it
            g &= self.alive_at[x]
        inside = frozenset() if after is None and x != self.f.entry else SAVED
        m = sum(1 << int(r[1:]) for r in true - inside - dirty if (self.alive is None or r in self.put_at(x)) and
                (r not in SAVED or x == self.f.entry or r in self.noted(x)))
        o = [ind + "EE_NAR(0x%08Xu, 0x%08Xu);" % (m, x)] if m else []
        g = sorted(g - {"r31"} - dirty - (after & self.res if after is not None else frozenset()), key=reg_key)
        if not g:
            return o
        o.append(ind + "if(__builtin_expect(%s, 0))" % " | ".join("EE_NSX(%s)" % (r if after is not None and r in self.res else "s->gpr[%s].sd[0]" % r[1:]) for r in g))
        o.append(ind + "{")
        o.extend(self.leave(pc, dirty, "ee_bail(0x%08Xu)" % pc, ind + "\t"))
        o.append(ind + "}")
        return o

    def clean_of(self, dirty):
        return LAZY - dirty - self.res

    def finite(self, order, blocks, sems, resume, entry):
        """Forward must-analysis of FPU locals known finite (fin_step), then
        drop their clamps. Entry, resume points and call returns know
        nothing (locals reloaded from ee_state)."""
        def run(s0, fin, rewrite):
            body, term, ds = sems[s0]
            for i, sm in body:
                if sm.emu:
                    return None
                if rewrite:
                    unclamp(sm, fin)
                fin = fin_step(i, sm, fin)
            if ds is not None:
                if ds[1].emu:
                    return fin  # not-taken likely branch skips the slot
                if rewrite:
                    unclamp(ds[1], fin)
                f0 = fin
                fin = fin_step(ds[0], ds[1], fin)
                if term is not None and term.is_branch and term.likely:
                    fin = fin & f0  # the not-taken side skips the slot
            return fin
        fin_in = {}
        preds = {x: [] for x in order}
        for s0 in order:
            b = blocks[s0]
            if b.kind in ("call", "callr", "syscall"):
                continue
            for x in b.succ:
                if x in preds:
                    preds[x].append(s0)
        work = list(order)
        out = {}
        while work:
            s0 = work.pop(0)
            if s0 == entry or s0 in resume:
                fi = frozenset()
            else:
                ins = [out[x] for x in preds[s0] if out.get(x) is not None]
                # predecessors not run yet count as "everything" (they are
                # all queued, so the result only shrinks to the fixpoint)
                fi = frozenset.intersection(*ins) if ins else frozenset()
            if fin_in.get(s0) == fi and s0 in out:
                continue
            fin_in[s0] = fi
            o = run(s0, set(fi), False)
            o = frozenset(o) if o is not None else None
            if out.get(s0, "x") != o:
                out[s0] = o
                for x in blocks[s0].succ:
                    if x in preds and s0 in preds[x] and x not in work:
                        work.append(x)
        for s0 in order:
            run(s0, set(fin_in.get(s0, frozenset())), True)

    def gen(self):
        f, p = self.f, self.p
        # never reached (after a branch that is always taken): not translated
        blocks = {x: b for x, b in f.blocks.items() if x in self.sv.state}
        order = sorted(blocks)
        global FLAGS_LIVE, NAR_NOW
        FLAGS_LIVE = any(p.insn(x).op == "cfc2" and p.insn(x).rd in (16, 17)
                         for b in blocks.values() for x in range(b.start, b.end + 4, 4))
        # semantics, emu splits
        sems = {}
        for s0 in order:
            b = blocks[s0]
            body, term, ds = self.block_insns(b)
            sems[s0] = (self.given_back(pair_sems(body)), term, self.given_back([(ds, slot_sem(ds))])[0] if ds is not None else None)
            if FLAGS_LIVE:
                kill_flags([sm for _, sm in sems[s0][0]] + ([sems[s0][2][1]] if ds is not None else []))
        # resume points
        resume = set()
        for s0 in order:
            b = blocks[s0]
            if b.kind in ("call", "callr", "syscall"):
                resume.update(x for x in b.succ)
            for x in b.succ:
                if x <= s0 and x in blocks:
                    resume.add(x)
        for s0 in order:
            body, term, ds = sems[s0]
            for i, sm in body:
                if sm.emu and i.pc + 4 in blocks:
                    resume.add(i.pc + 4)
        resume.discard(f.entry)
        self.finite(order, blocks, sems, resume, f.entry)
        # every local the function touches
        regs = set()
        for s0 in order:
            body, term, ds = sems[s0]
            for i, sm in body + ([ds] if ds else []):
                regs |= sm.uses | sm.defs | sm.cuses | sm.cdefs
            if term is not None:
                regs |= self.term_uses(term)
                if term.op in ("jal", "jalr"):
                    regs.add("r31" if term.op == "jal" else "r%d" % term.rd)
        regs.discard("r0")
        regs.update(self.args)
        if any(b.kind == "call" and b.target in self.gives for b in blocks.values()):
            regs.add("r2")
        self.res = frozenset(regs & SAVED)
        self.res_live(order, blocks, sems)
        regs = sorted(regs, key=reg_key)
        self.owing(order, blocks, f.entry)
        self.owed = 0
        dirty_in = self.dirty_flow(order, blocks, sems, f.entry)
        self.din = dirty_in
        name = "f_%08X" % f.entry
        o = self.out
        o.append("/* %08X: %d blocks */" % (f.entry, len(blocks)))
        frames = len(o)
        o.append(proto(f.entry))
        o.append("{")
        decl = [r for r in regs]
        ints = [r for r in decl if r.startswith("r") or r in ("hi", "lo", "hi1", "lo1")]
        flts = [r for r in decl if r.startswith("f") and r != "fcc"]
        ints_at = len(o)
        if flts:
            o.append("\tfloat %s;" % ", ".join(flts))
        if "fcc" in decl:
            o.append("\tuint32_t fcc;")
        if f.entry in NAPS:
            # called over and over by the loops that wait for a video or a file: at most one call
            # every NAPS ticks, the EE is idle in between and the call starts again
            o.append("\tstatic uint32_t last;")
            o.append("\tif(ee_quota >= EE_OUT && s->cop0[9] - last < %du)" % NAPS[f.entry])
            o.append("\t{")
            o.append("\t\ts->exception = 3;")
            o.extend("\t\ts->gpr[%s].sd[0] = (int32_t)%s;" % (r[1:], a) for r, a in ARG_NAMES if r in self.args)
            o.append("\t\tee_go(0x%08Xu);" % f.entry)
            o.append("\t\t" + self.gone())
            o.append("\t}")
            o.append("\tif(ee_quota >= EE_OUT) last = s->cop0[9];")
        o.append("\tuint32_t ra;")
        self.regs = decl
        LIN = self.liveness(order, blocks, sems, dirty_in)
        self.LIN = LIN
        self.narrow(order, blocks, sems, resume, f.entry)
        o[ints_at:ints_at] = ["\t%s %s;" % (t, ", ".join(v)) for t, v in (("int32_t", [r for r in ints if r in self.i32]),
                                                                       ("int64_t", [r for r in ints if r not in self.i32])) if v]
        self.hosts(order, blocks, sems, f.entry)
        if self.hregs:
            o.append("\tchar %s;" % ", ".join("*h%d" % n for n in sorted(self.hregs)))
        if self.sp:
            o.append("\th29 = ee_hsp(s->gpr[29].w[0]);")
        NAR_NOW = frozenset()
        if resume:
            o.append("\tif(__builtin_expect(ee_quota < EE_OUT, 0))")
            o.append("\t{")
            o.append("\t\tee_quota = ee_rest;")
            o.append("\t\tswitch(ee_at)")
            o.append("\t\t{")
            for x in sorted(resume):
                lv = sorted((r for r in LIN.get(x, ()) if r not in LAZY or r in dirty_in.get(x, ()) or r in self.res), key=reg_key)
                gd = [c.strip() for c in self.guard(x, "")]
                for n in sorted(self.hin.get(x, frozenset()) - self.sp):
                    gd.extend(c.strip() for c in self.host_find(n, self.uin[x].get(n, 0), None, x, ""))
                if self.owe[x]:
                    gd.append("ee_quota += %d;" % self.owe[x])
                d = self.frame(x) if any(v[1] is not None for v in self.sv.at[x][1].values()) else None
                o.append("\t\tcase 0x%08Xu: %s%s%sgoto L_%08X;" % (x, "ee_back(&%s); " % d if d else "", "".join(load(r) + " " for r in lv),
                                                         "".join(g + " " for g in gd), x))
            o.append("\t\tdefault: ee_bad_resume(); " + self.gone())
            o.append("\t\t}")
            o.append("\t}")
        lv = sorted((r for r in LIN.get(f.entry, ()) if r not in LAZY or r in dirty_in.get(f.entry, ()) or r in self.res), key=reg_key)
        o.extend("\t%s = (int64_t)(int32_t)%s;" % x for x in ARG_NAMES if x[0] in self.args)
        o.extend("\ts->gpr[%s].sd[0] = (int64_t)(int32_t)%s;" % (r[1:], a) for r, a in ARG_NAMES if r in self.args and r not in dirty_in[f.entry] and
                 (self.alive is None or r in self.alive_at[f.entry]))
        lv = [r for r in lv if r not in self.args]
        if lv:
            o.append("\t" + " ".join(load(r) for r in lv))
        o.extend(self.guard(f.entry, "\t", dirty=frozenset(self.args) & dirty_in[f.entry]))
        if order[0] != f.entry:
            o.append("\tgoto L_%08X;" % f.entry)
        for s0 in order:
            self.gen_block(blocks[s0], sems[s0], set(dirty_in.get(s0, ())), resume)
        o.extend(self.leaves())
        o.append("}")
        o.append("")
        o[frames:frames] = ["static const struct ee_frame D_%08X_%d = {0x%Xu, 0x%Xu, %d, {%s}};" % (f.entry, n, d[0], d[1], d[2], ", ".join(map(str, d[3])))
                            for d, n in self.frames.items()]
        # the state is where the compiler does not have to look for it
        self.out = [STATE.sub("ee_s", c) for c in o]
        return name, sorted(resume)

    # ---- host addresses of pointers
    # registers that a call gives back unchanged (the MIPS ABI; checked over the whole game but for these functions)
    KEPT = frozenset([16, 17, 18, 19, 20, 21, 22, 23, 29, 30])
    NOT_ABI = {0x00100008, 0x0050C054, 0x005760FC, 0x00596988, 0x005A0100}

    def kept(self, term):
        return frozenset([29]) if term.op == "jal" and term.target in self.NOT_ABI else self.KEPT

    @staticmethod
    def derived(i):
        """(destination, source, constant) if i makes a pointer from another."""
        if i.op in ("addiu", "daddiu", "addi", "daddi") and i.rt and i.rs:
            return i.rt, i.rs, simm(i.imm)
        if i.op in ("daddu", "addu", "or", "dadd", "add") and i.rd and (i.rs == 0) != (i.rt == 0):
            return i.rd, i.rs or i.rt, 0
        return None

    @staticmethod
    def gdefs(sm):
        return {int(r[1:]) for r in sm.defs | sm.cdefs if r[0] == "r"}

    def hosts(self, order, blocks, sems, entry):
        """What each access does (self.hact[pc]): ("h", n): through h<n>;
        ("first", n): looks r<n> up and keeps it; ("const", address); None: as
        it comes. self.hin: the h<n> each block expects; self.hset[pc]: h<n>
        made from another, after the instruction."""
        # known addresses: forward must-analysis of constants
        def kstep(i, sm, k):
            d = self.gdefs(sm)
            if not d:
                return k
            v = None
            if i.op == "lui":
                v = i.uimm << 16 & 0xFFFFFFFF
            elif i.op in ("addiu", "daddiu") and i.rs in k:
                v = (k[i.rs] + simm(i.imm)) & 0xFFFFFFFF
            elif i.op == "ori" and i.rs in k:
                v = k[i.rs] | i.uimm
            elif i.op in ("daddu", "addu", "or") and i.rs in k and i.rt in k:
                v = k[i.rs] + k[i.rt] if i.op != "or" else k[i.rs] | k[i.rt]
                v &= 0xFFFFFFFF
            k = {r: x for r, x in k.items() if r not in d}
            if v is not None:
                k.update((r, v) for r in d)
            return k

        def krun(s0, k, rec=None):
            body, term, ds = sems[s0]
            for i, sm in body:
                if rec is not None:
                    rec[i.pc] = k
                if sm.emu:
                    return []
                k = kstep(i, sm, k)
            b = blocks[s0]
            if term is None:
                return [(b.succ[0], k)] if b.kind == "fall" else []
            k0 = k
            if ds[1].emu:
                return [(b.succ[1], k0)] if term.is_branch and term.likely else []
            if term.op in ("jal", "jalr"):
                k = {r: x for r, x in k.items() if r != (31 if term.op == "jal" else term.rd)}
            if rec is not None:
                rec[ds[0].pc] = k
            k = kstep(ds[0], ds[1], k)
            if term.op in ("jal", "jalr"):
                return [(b.succ[0], {r: v for r, v in k.items() if r in self.kept(term) or r == 0})]
            if term.is_branch and term.likely:
                return [(b.succ[0], k), (b.succ[1], k0)]
            return [(x, k) for x in b.succ] if term.is_branch or b.kind in ("jtab", "jump") else []
        kin = {entry: {0: 0}}
        work = [entry] + [x for x in order if x != entry]
        started = set()
        while work:
            s0 = work.pop(0)
            if s0 not in kin:
                continue
            started.add(s0)
            for x, k in krun(s0, kin[s0]):
                if x not in blocks:
                    continue
                new = k if x not in kin else {r: v for r, v in kin[x].items() if k.get(r) == v}
                if x not in kin or new != kin[x]:
                    kin[x] = new
                    if x not in work:
                        work.append(x)
        known = {}
        for s0 in order:
            krun(s0, kin.get(s0, {0: 0}), known)

        def base(i, sm):
            """Register whose host address the access wants, None if its address is known."""
            if sm.mem is None or sm.mem[0] in known.get(i.pc, {}):
                return None
            return sm.mem[0]

        # registers used as pointers later on, before they change: {register: offset of an access}
        def uback(i, sm, u):
            d = self.gdefs(sm)
            t = self.derived(i)
            src = None
            if t and t[0] in u:
                src = (t[1], u[t[0]] + t[2])
            if d & u.keys():
                u = {r: x for r, x in u.items() if r not in d}
            if src and src[0] not in known.get(i.pc, {}):
                u = dict(u)
                u.setdefault(*src)
            b = base(i, sm)
            if b is not None:
                u = dict(u)
                u[b] = sm.mem[1]
            return u

        def urun(s0, uin, rec=None):
            body, term, ds = sems[s0]
            b = blocks[s0]
            k = next((n for n, (i, sm) in enumerate(body) if sm.emu), None)
            u = {}
            if k is not None:
                body = body[:k]
            elif term is None:
                if b.kind == "fall":
                    u = uin.get(b.succ[0], {})
            elif term.op in ("jal", "jalr"):
                u = {r: x for r, x in uin.get(b.succ[0], {}).items() if r in self.kept(term)}
                if not ds[1].emu:
                    if rec is not None:
                        rec[ds[0].pc] = u
                    u = uback(ds[0], ds[1], u)
            elif term.is_branch or b.kind in ("jtab", "jump"):
                for x in b.succ:
                    for r, o in uin.get(x, {}).items():
                        u = dict(u)
                        u.setdefault(r, o)
                if not ds[1].emu:
                    if rec is not None:
                        rec[ds[0].pc] = u
                    v = uback(ds[0], ds[1], u)
                    u = {**uin.get(b.succ[1], {}), **v} if term.is_branch and term.likely else v
            elif not ds[1].emu:
                if rec is not None:
                    rec[ds[0].pc] = u
                u = uback(ds[0], ds[1], u)
            for i, sm in reversed(body):
                if rec is not None:
                    rec[i.pc] = u
                u = uback(i, sm, u)
            return u
        uin = {}
        changed = True
        while changed:
            changed = False
            for s0 in reversed(order):
                u = urun(s0, uin)
                if u.keys() != uin.get(s0, {}).keys() or s0 not in uin:
                    uin[s0] = {**u, **uin.get(s0, {})}
                    changed = True
        after = {}  # by pc: pointers wanted after the instruction
        for s0 in order:
            urun(s0, uin, after)

        # h<n> that are there: forward
        def hstep(i, sm, av, slot, rec):  # slot: no way out from here
            b = base(i, sm)
            if rec is not None:
                k = known.get(i.pc, {})
                self.hact[i.pc] = None
                if sm.mem is not None and sm.mem[0] in k:
                    self.hact[i.pc] = ("const", (k[sm.mem[0]] + sm.mem[1]) & 0xFFFFFFFF)
            if b is not None:
                if b in av:
                    if rec is not None:
                        self.hact[i.pc] = ("h", b)
                elif not slot and b in after.get(i.pc, {}) and b not in self.gdefs(sm):
                    if rec is not None:
                        self.hact[i.pc] = ("first", b)
                    av = av | {b}
            d = self.gdefs(sm)
            t = self.derived(i)
            made = t is not None and t[1] in av and t[0] in after.get(i.pc, {})
            if len(d) == 1 and i.pc in known:
                n = next(iter(d))
                v = kstep(i, sm, known[i.pc]).get(n)
                if v is not None and v < RAM_SIZE and n in after.get(i.pc, {}) and n != 29:
                    t, made = (n, "R", v), True
            if rec is not None:
                self.hset[i.pc] = t if made else None
                if 29 in d and 29 in after.get(i.pc, {}) and not made:
                    self.hset[i.pc] = (29, None, 0)
            keep = {29} if 29 in av and 29 in after.get(i.pc, {}) else set()
            av = (av - d) | (keep & d)
            return av | {t[0]} if made else av

        def hrun(s0, av, rec=None):
            body, term, ds = sems[s0]
            b = blocks[s0]
            for i, sm in body:
                if sm.emu:
                    return []
                av = hstep(i, sm, av, s0 in MMIO, rec)
            if rec is not None:
                self.hout[s0] = av
            if term is None:
                return [(b.succ[0], av)] if b.kind == "fall" else []
            if ds[1].emu:
                return [(b.succ[1], av)] if term.is_branch and term.likely else []
            a0 = av
            if term.op in ("jal", "jalr"):
                av = av - {31 if term.op == "jal" else term.rd}
            av = hstep(ds[0], ds[1], av, True, rec)
            if rec is not None:
                self.hout2[s0] = av & self.kept(term) if term.op in ("jal", "jalr") else av
            if term.op in ("jal", "jalr"):
                return [(b.succ[0], av & self.kept(term))]
            if term.is_branch and term.likely:
                return [(b.succ[0], av), (b.succ[1], a0)]
            return [(x, av) for x in b.succ] if term.is_branch or b.kind in ("jtab", "jump") else []
        sp = {29} if any(sm.mem and sm.mem[0] == 29 for s0 in order for i, sm in sems[s0][0] + ([sems[s0][2]] if sems[s0][2] else [])) else set()
        no = {0} | {int(r[1:]) for x, g in LEFTOVERS.items() if x in blocks for r in g}
        hin = {x: frozenset(uin[x].keys() - no) for x in order}
        hin[entry] = frozenset(sp)
        while True:
            fwd, back = {x: [] for x in order}, {x: [] for x in order}
            for s0 in order:
                for x, av in hrun(s0, hin[s0]):
                    if x in hin:
                        (back if x <= s0 else fwd)[x].append(av)
            new = {}
            for x in order:
                if x == entry:
                    new[x] = frozenset(sp)
                    for a in back[x]:
                        new[x] &= a
                    continue
                h = hin[x]
                # a loop: looked up on the way in (goto()), if the turns keep it
                for a in back[x] if back[x] and x not in MMIO else back[x] + fwd[x]:
                    h = h & a
                if not back[x] and not fwd[x]:
                    h = frozenset()
                new[x] = h | (sp & hin[x])
            if new == hin:
                break
            hin = new
        self.hin, self.uin, self.sp = hin, uin, sp
        self.hact, self.hset, self.hout, self.hout2 = {}, {}, {}, {}
        for s0 in order:
            hrun(s0, hin[s0], True)
        self.hregs = {t[1] for t in self.hact.values() if t and t[0] in ("h", "first")} | \
            {t[0] for t in self.hset.values() if t} | {n for x in order for n in hin[x]} | sp
        self.known_ram = any(t and t[0] == "const" and t[1] < RAM_SIZE for t in self.hact.values()) or \
            any(t and t[1] == "R" for t in self.hset.values())

    def host_code(self, i, sm):
        """The code of an access, through the host address it was given."""
        t = self.hact.get(i.pc)
        if t is None:
            return sm.code
        if t[0] == "const":
            a = t[1]
            if a < RAM_SIZE:
                return hosted(sm.code, lambda g: "EE_R(0x%08Xu)" % a)
            return sm.code
        o = sm.mem[1]
        f = "EE_HA" if t[1] == 29 and o % 16 == 0 else "EE_H"
        return hosted(sm.code, lambda g: "%s(h%d, %d, %s)" % (f, t[1], o, g))

    def host_find(self, n, off, dirty, pc, ind, back=0):
        """h<n> = host address of r<n>, or leave to the emulator at pc. dirty None: everything is in ee_state; back:
        instructions of the block that did not run"""
        r = "r%d" % n
        v = "(uint32_t)" + r if dirty is not None and (r in self.res or r in dirty) else "s->gpr[%d].w[0]" % n
        o = [ind + "h%d = ee_rb + %s;" % (n, v)]
        # a constant that goes forward does not leave the RAM: nothing is addressed over its end
        o.append(ind + "if(!EE_IN_RAM(%s%s))" % (v, " + %du" % (off & 0xFFFFFFFF) if (off & 0xFFFFFFFF) >= 0x8000 else ""))
        o.append(ind + "{")
        o.append(ind + "\tuintptr_t p = EE_PAGE(%s + %du);" % (v, off & 0xFFFFFFFF))
        o.append(ind + "\tif(__builtin_expect(!p, 0))")
        o.append(ind + "\t{")
        q = self.settle(back) if dirty is not None else None
        o.extend(ind + "\t\t" + c for c in q or [])
        o.extend(self.leave(pc, dirty or set(), "ee_bail(0x%08Xu)" % pc, ind + "\t\t"))
        o.append(ind + "\t}")
        o.append(ind + "\th%d = (char*)(p + %s);" % (n, v))
        o.append(ind + "}")
        return o

    def host_after(self, i, dirty, ind):
        t = self.hset.get(i.pc)
        if not t:
            return []
        if t[1] is None:
            v = "s->gpr[29].w[0]" if "r29" not in dirty else "(uint32_t)r29"
            return [ind + "h29 = ee_hsp(%s);" % v]
        if t[1] == "R":
            return [ind + "h%d = ee_rb + 0x%08Xu;" % (t[0], t[2])]
        return [ind + "h%d = h%d + (%d);" % t] if t[0] != t[1] or t[2] else []

    def term_uses(self, t):
        op = t.op
        if op in ("beq", "bne", "beql", "bnel"):
            return {"r%d" % t.rs, "r%d" % t.rt} - {"r0"}
        if op in ("blez", "bgtz", "bltz", "bgez", "blezl", "bgtzl", "bltzl", "bgezl"):
            return {"r%d" % t.rs} - {"r0"}
        if op.startswith("bc1"):
            return {"fcc"}
        if op in ("jr", "jalr"):
            return {"r%d" % t.rs} - {"r0"}
        return set()

    def back(self, sm, live, dirty):
        """Live set before a Sem, given the live set after it and the dirty
        set before it (state-based instructions store their dirty operands)."""
        return (live - sm.defs - sm.cdefs) | sm.uses | (sm.cuses & (dirty | self.res))

    def live_block(self, b, semb, dirty_in, LIN):
        """Locals live at the start of block b: read before written, or stored
        (dirty, see dirty_flow) at an exit or call before being written.
        Mirrors gen_block."""
        body, term, ds = semb
        dirty = set(dirty_in)
        dpts = []
        live = None
        for i, sm in body:
            dpts.append(dirty)
            if sm.emu:
                live = set(dirty) | self.need[i.pc]
                break
            dirty = self.xf(dirty, sm, i.pc)
        if live is None:
            live = self.live_term(b, term, ds, dirty, LIN)
            n = len(body)
        else:
            n = len(dpts) - 1
        for k in range(n - 1, -1, -1):
            live = self.back(body[k][1], live, dpts[k])
        return live

    def live_edge(self, src, dst, dirty, LIN):
        dirty = self.on_edge(dirty, dst)
        live = set(LIN.get(dst, ())) | (dirty - self.din.get(dst, set())) | self.need.get(dst, frozenset())
        if dst <= src:  # back edge: quota exit stores the dirty locals
            live |= dirty
        return live

    def live_term(self, b, term, ds, dirty, LIN):
        if term is None:
            if b.kind == "fall":
                return self.live_edge(b.start, b.succ[0], dirty, LIN)
            return set(dirty)
        dsi, dsm = ds
        tu = self.term_uses(term) if b.kind != "ret" else set()
        out = set(dirty) | self.need[term.pc]
        if term.op in EMU_OPS:
            return out
        if dsm.emu:
            if term.is_branch and term.likely:
                return out | self.live_edge(b.start, b.succ[1], dirty, LIN) | tu
            return out
        d2 = self.xf(set(dirty), dsm, dsi.pc)
        op = term.op
        if term.is_branch:
            taken = self.live_edge(b.start, b.succ[0], d2, LIN)
            if term.likely:
                return self.back(dsm, taken, dirty) | self.live_edge(b.start, b.succ[1], dirty, LIN) | tu
            after = taken | self.live_edge(b.start, b.succ[1], d2, LIN)
            return self.back(dsm, after, dirty) | tu
        if op in ("jal", "jalr"):
            link = "r31" if op == "jal" else "r%d" % term.rd
            dl = self.linked(dirty, link, term.pc)
            d2 = self.xf(set(dl), dsm, dsi.pc)
            live = set(LIN.get(b.succ[0], ()))
            live -= set(self.reloaded())
            live |= d2 | self.need[b.succ[0]]
            live = self.back(dsm, live, dl)
            live.discard(link)
            if op == "jalr":
                live |= tu
            return live
        if op == "jr":
            if b.kind == "jtab":
                live = set(d2)
                for x in b.succ:
                    live |= self.live_edge(b.start, x, d2, LIN)
            else:
                live = set(d2)
            return self.back(dsm, live, dirty) | tu
        if op == "j":
            if b.kind == "tail":
                live = set(d2)
            else:
                live = self.live_edge(b.start, b.succ[0], d2, LIN)
            return self.back(dsm, live, dirty)
        raise NotImplementedError(op)

    def liveness(self, order, blocks, sems, dirty_in):
        LIN = {}
        changed = True
        while changed:
            changed = False
            for s0 in reversed(order):
                lv = self.live_block(blocks[s0], sems[s0], dirty_in.get(s0, set()), LIN)
                if lv != LIN.get(s0):
                    LIN[s0] = lv
                    changed = True
        return LIN

    def reloaded(self):
        return [r for r in self.regs if r not in self.res]

    def edges_out(self, b, semb, din):
        """(successor, dirty set on that edge) for the block's local edges."""
        body, term, ds = semb
        d = set(din)
        for i, sm in body:
            if sm.emu:
                return []
            d = self.xf(d, sm, i.pc)
        if term is None:
            return [(b.succ[0], self.on_edge(d, b.succ[0]))] if b.kind == "fall" else []
        if term.op in EMU_OPS:
            return []
        if ds[1].emu:
            return [(b.succ[1], self.on_edge(d, b.succ[1]))] if term.is_branch and term.likely else []
        op = term.op
        if op in ("jal", "jalr"):
            return [(b.succ[0], self.on_edge({"r2"} if op == "jal" and term.target in self.gives else set(), b.succ[0]))]
        dd = self.xf(set(d), ds[1], ds[0].pc)
        if term.is_branch:
            if term.likely:
                return [(b.succ[0], self.on_edge(dd, b.succ[0])), (b.succ[1], self.on_edge(d, b.succ[1]))]
            return [(x, self.on_edge(dd, x)) for x in b.succ]
        if b.kind in ("jtab", "jump"):
            return [(x, self.on_edge(dd, x)) for x in b.succ]
        return []

    def dirty_flow(self, order, blocks, sems, entry):
        """Dirty locals (written since the last store to ee_state) at block
        entries. Over forward edges a local counts as dirty only if it is
        dirty on every incoming edge: edges where it is dirty but the target
        does not expect it store it (edge()); so a path pays only for what it
        writes. Over back edges (loops) the sets are joined: no store per
        iteration."""
        din = {x: set() for x in order}
        while True:
            fwd = {x: [] for x in order}
            back = {x: [] for x in order}
            fwd[entry].append(self.on_edge(set(self.args), entry))
            for s0 in order:
                for x, dd in self.edges_out(blocks[s0], sems[s0], din[s0]):
                    if x in din:
                        (back if x <= s0 else fwd)[x].append(dd)
            new = {}
            for x in order:
                d = set.intersection(*fwd[x]) if fwd[x] else set()
                for dd in back[x]:
                    d |= dd
                new[x] = d
            if new == din:
                return din
            din = new

    # ---- emission
    def sync(self, dirty, ind):
        return [ind + store(r) for r in sorted(dirty, key=reg_key)]

    def settle(self, back=0):
        """Counts what the blocks since the last count have used (self.owed: a row of blocks counts once), before the
        quota is looked at or the function left. back: instructions of the block that did not run."""
        n = self.owed - back
        return ["ee_quota -= %d;" % n if n > 0 else "ee_quota += %d;" % -n] if n else []

    def owing(self, order, blocks, entry):
        """self.owe[x]: what is still to be counted when block x starts, the same from everywhere. Nothing after a call,
        nor at the head of a loop, which looks at the quota."""
        self.owe = {}
        outs = {x: [] for x in order}
        heads = {x for s0 in order for x in blocks[s0].succ if x <= s0}
        for s0 in order:
            b = blocks[s0]
            self.owe[s0] = n = 0 if s0 == entry or s0 in heads or not outs[s0] else min(outs[s0])
            n = 0 if b.kind in ("call", "callr", "syscall") else n + (b.end - b.start) // 4 + 1
            for x in b.succ:
                if x > s0 and x in outs:
                    outs[x].append(n)

    def exit_host(self, dirty, pc, ind):
        """Exit to the emulator (quota, instruction it runs)"""
        return [ind + c for c in self.settle()] + self.leave(pc, dirty, "ee_go(0x%08Xu)" % pc, ind)

    def emit_sem(self, i, sm, dirty, ind, rem=0):
        o = []
        t = self.hact.get(i.pc)
        if t and t[0] == "first":
            o.extend(self.host_find(t[1], sm.mem[1], dirty, i.pc, ind, rem))
        for r in sorted(sm.cuses & (dirty | self.res), key=reg_key):
            o.append(ind + store(r))
        clean = (sm.uses & LAZY) - dirty - self.res
        for r in sorted(clean & sm.rmw, key=reg_key):
            o.append(ind + load(r))
        clean -= sm.rmw
        o.extend(ind + lazify(c, clean) for c in self.host_code(i, sm))
        for r in sorted(sm.cdefs - (LAZY - self.res), key=reg_key):
            o.append(ind + load(r))
        dirty = self.xf(dirty, sm, i.pc)
        o.extend(self.host_after(i, dirty, ind))
        return o, dirty

    def goto(self, src, dst, dirty, ind, av=frozenset()):
        """Edge to dst: store the dirty locals dst does not expect, load the
        ones it expects that are clean here, quota check on back edges."""
        owed = self.owed
        self.owed = self.owe[dst]
        try:
            return ([ind + "ee_quota -= %d;" % (owed - self.owed)] if owed != self.owed else []) + self.goto1(src, dst, dirty, ind, av)
        finally:
            self.owed = owed

    def goto1(self, src, dst, dirty, ind, av):
        dirty = self.on_edge(dirty, dst)
        o = self.sync(dirty - self.din.get(dst, set()), ind)
        need = (self.din.get(dst, set()) & LAZY & self.LIN.get(dst, set())) - dirty
        if need:
            o.append(ind + " ".join(load(r) for r in sorted(need, key=reg_key)))
        if dst == src and src in self.p.idle or (src, dst) in YIELDS:
            # nothing changes before the end of the slice: leave the rest of it (MIPS_EXCEPTION_IDLE)
            o.append(ind + "s->exception = 3;")
            return o + self.exit_host(dirty, dst, ind)
        for n in sorted(self.hin.get(dst, frozenset()) - av):
            o.extend(self.host_find(n, self.uin[dst].get(n, 0), dirty, dst, ind))
        if dst <= src:
            o.append(ind + "if(__builtin_expect(ee_quota <= %d, 0) && ee_over(%d))" % (self.owed, self.owed))
            o.append(ind + "{")
            o.extend(self.exit_host(dirty, dst, ind + "\t"))
            o.append(ind + "}")
        o.append(ind + "goto L_%08X;" % dst)
        return o

    def ask(self, b, i, dirty):
        """syscall, ei: the emulator does it at once when nothing else changes for the program (no other thread, no
        interrupt). Otherwise the function is left"""
        global NAR_NOW
        o, to, before = self.out, b.succ[0], NAR_NOW
        o.extend(["\t" + c for c in self.settle()] + self.sync(dirty, "\t"))
        o.append("\t{")
        o.append("\t\tuint32_t at = ee_ask(0x%08Xu, %d);" % (i.pc, i.op == "ei"))
        o.append("\t\tif(at)")
        o.append("\t\t{")
        o.extend(self.leave(i.pc, set(), "ee_go(at)", "\t\t\t"))
        o.append("\t\t}")
        self.owed = 0
        NAR_NOW = NAR_NOW & self.res
        lv = [r for r in self.reloaded() if r in self.LIN[to] and (r not in LAZY or r in self.din.get(to, ()))]
        if lv:
            o.append("\t\t" + " ".join(load(r) for r in lv))
        o.extend(self.guard(to, "\t\t", to, before))
        for n in sorted(self.hin.get(to, frozenset()) - self.sp):
            o.extend(self.host_find(n, self.uin[to].get(n, 0), set(), to, "\t\t"))
        o.append("\t}")
        o.append("\tgoto L_%08X;" % to)

    def gen_block(self, b, semb, dirty, resume):
        global NAR_NOW
        o = self.out
        p = self.p
        body, term, ds = semb
        f_entry = self.f.entry
        o.append("L_%08X:" % b.start)
        o.append("\tEE_BLK(0x%08Xu);" % b.start)
        if b.start in SPINS:
            o.append(SPINS[b.start].strip("\n"))
        if self.LEAVE and b.start in resume:
            self.owed, NAR_NOW = self.owe[b.start], self.nar_at[body[0][0].pc] if body else self.nar_end[b.start]
            o.append("\tif(ee_leave_now())")
            o.append("\t{")
            o.extend(self.exit_host(dirty, b.start, "\t\t"))
            o.append("\t}")
        self.owed = self.owe[b.start] + (b.end - b.start) // 4 + 1
        for i, sm in body:
            o.append("\t/* %08X %s */" % (i.pc, disasm(i)))
            hook(i.pc, o)
            NAR_NOW = self.nar_at[i.pc]
            if sm.emu:
                if b.kind == "syscall" and i.pc == b.end and b.succ[0] in self.LIN:
                    self.ask(b, i, dirty)
                else:
                    o.extend(self.exit_host(dirty, i.pc, "\t"))
                return
            lines, dirty = self.emit_sem(i, sm, dirty, "\t", (b.end - i.pc) // 4 + 1)
            o.extend(lines)
        av, av2 = self.hout[b.start], self.hout2.get(b.start, frozenset())
        end = NAR_NOW = self.nar_end[b.start]
        after = self.nar_after.get(b.start, end)
        if term is None:
            if b.kind == "fall":
                o.extend(self.goto(b.start, b.succ[0], dirty, "\t", av))
            elif b.kind == "syscall":
                pass  # the syscall itself was an emu exit
            else:
                o.extend(self.leave(b.end, dirty, "ee_go(0x%08Xu)" % (b.end + 4), "\t"))
            return
        dsi, dsm = ds
        o.append("\t/* %08X %s */" % (term.pc, disasm(term)))
        hook(term.pc, o)
        o.append("\t/* %08X %s (delay) */" % (dsi.pc, disasm(dsi)))
        if term.op in EMU_OPS:
            o.extend(self.exit_host(dirty, term.pc, "\t"))
            return
        if dsm.emu:
            # let the emulator run the jump and its delay slot; a likely branch
            # only runs the slot when taken (e.g. beql v0, zero / break)
            if term.is_branch and term.likely:
                o.append("\tif(%s)" % lazify(narrowed(branch_cond(term), end), self.clean_of(dirty)))
                o.append("\t{")
                o.extend(self.exit_host(dirty, term.pc, "\t\t"))
                o.append("\t}")
                o.extend(self.goto(b.start, b.succ[1], dirty, "\t", av))
            else:
                o.extend(self.exit_host(dirty, term.pc, "\t"))
            return
        op = term.op
        ret = term.pc + 8
        if op in ("beq", "beql") and term.rs == term.rt:  # always
            lines, dirty = self.emit_sem(dsi, dsm, dirty, "\t")
            o.extend(lines)
            NAR_NOW = after
            o.extend(self.goto(b.start, b.succ[0], dirty, "\t", av2))
            return
        if term.is_branch:
            cond = lazify(narrowed(branch_cond(term), end), self.clean_of(dirty))
            if term.likely:
                o.append("\tif(%s)" % cond)
                o.append("\t{")
                lines, d2 = self.emit_sem(dsi, dsm, set(dirty), "\t\t")
                o.extend(lines)
                NAR_NOW = after
                o.extend(self.goto(b.start, b.succ[0], d2, "\t\t", av2))
                o.append("\t}")
                NAR_NOW = end
                o.extend(self.goto(b.start, b.succ[1], dirty, "\t", av))
            else:
                o.append("\t{")
                o.append("\t\tint c = %s;" % cond)
                lines, d2 = self.emit_sem(dsi, dsm, set(dirty), "\t\t")
                o.extend(lines)
                NAR_NOW = after
                o.append("\t\tif(c)")
                o.append("\t\t{")
                o.extend(self.goto(b.start, b.succ[0], d2, "\t\t\t", av2))
                o.append("\t\t}")
                o.extend(self.goto(b.start, b.succ[1], d2, "\t\t", av2))
                o.append("\t}")
            return
        if op in ("jal", "jalr"):
            if op == "jalr":
                o.append("\t{")
                o.append("\t\tuint32_t t = (uint32_t)%s;" % lazify(R(term.rs), self.clean_of(dirty)))
                link = "r%d" % term.rd
            else:
                o.append("\t{")
                link = "r31"
            if link != "r0":
                o.append("\t\t%s = 0x%08X;" % (link, ret))
                NAR_NOW = NAR_NOW | {link}
            dirty = self.linked(dirty, link, term.pc)
            lines, dirty = self.emit_sem(dsi, dsm, dirty, "\t\t")
            o.extend(lines)
            NAR_NOW = after
            g = term.target if op == "jal" else None
            args, dirty = self.pass_args(g, dirty - {"r31"})
            o.extend(self.sync(dirty, "\t\t"))
            ra = g in WANTS_RA
            if ra:
                o.append("\t\ts->gpr[31].w[0] = 0x%08Xu;" % ret)
            o.extend("\t\t" + c for c in self.settle())
            poison = self.dead(term, "\t\t", ra, self.byreg.get(g, ("r4",)))
            if poison:  # the arguments may come from there
                names = ["p%d" % k for k in range(args.count(","))]
                o.extend("\t\tuint32_t %s = %s;" % x for x in zip(names, args[2:].split(", ")))
                args = "".join(", " + n for n in names)
            args = args[2:]
            o.extend(poison)
            given = g in self.gives
            if given:
                o.append("\t\tuint32_t v = %s(%s);" % (CALLS.get(term.pc, "f_%08X" % g), args))
            elif g in self.known:
                o.append("\t\tf_%08X(%s);" % (g, args))
            else:
                o.append("\t\tee_call(%s, %s);" % (args, "0x%08Xu" % g if g is not None else "t"))
            self.owed = 0
            to = b.succ[0]
            o.append("\t\tif(__builtin_expect(ee_quota < EE_OUT, 0))")
            o.append("\t\t{")
            o.extend(self.leave(to, set(), None, "\t\t\t", True))
            o.append("\t\t}")
            dirty = self.on_edge({"r2"} if given else set(), to)
            if dirty:
                o.append("\t\tr2 = (int64_t)(int32_t)v;")
                NAR_NOW = NAR_NOW | dirty
                if "r2" not in self.din.get(to, ()):
                    o.extend(self.sync(dirty, "\t\t"))
                    dirty = set()
            lv = [r for r in self.reloaded() if r in self.LIN.get(to, ()) and r not in dirty
                  and (r not in LAZY or r in self.din.get(to, ()))]
            if lv:
                o.append("\t\t" + " ".join(load(r) for r in lv))
            o.extend(self.guard(ret, "\t\t", to, after, frozenset(dirty)))
            for n in sorted(self.hin.get(to, frozenset()) - av2):
                o.extend(self.host_find(n, self.uin[to].get(n, 0), dirty, to, "\t\t"))
            o.append("\t}")
            o.append("\tgoto L_%08X;" % to)
            return
        if op == "jr":
            o.append("\t{")
            if b.kind != "ret":
                o.append("\t\tuint32_t t = (uint32_t)%s;" % lazify(R(term.rs), self.clean_of(dirty)))
            lines, dirty = self.emit_sem(dsi, dsm, dirty, "\t\t")
            o.extend(lines)
            NAR_NOW = after
            if b.kind == "jtab":
                o.append("\t\tswitch(t)")
                o.append("\t\t{")
                for x in b.succ:
                    o.append("\t\tcase 0x%08Xu:" % x)
                    o.extend(self.goto(b.start, x, dirty, "\t\t\t", av2))
                o.append("\t\tdefault: break;")
                o.append("\t\t}")
                o.extend("\t\t" + c for c in self.settle())
                o.extend(self.leave(dsi.pc, dirty, "ee_go(t)", "\t\t"))
            elif b.kind == "ret":
                given = f_entry in self.gives
                v = "r2" if "r2" in dirty else "s->gpr[2].w[0]"
                o.extend(self.sync(dirty - {"r2"} if given else dirty, "\t\t"))
                o.extend("\t\t" + c for c in self.settle())
                if given and self.alive is not None:
                    o.append("\t\tuint32_t v = (uint32_t)%s;" % v)
                    v = "v"
                o.extend(self.dead(term, "\t\t", apart=("r2",) if given else ()))
                o.append("\t\treturn (uint32_t)%s;" % v if given else "\t\treturn;")
            else:  # unknown target: native if it is an entry, else the emulator
                args, dirty = self.pass_args(None, dirty)
                o.extend(self.sync(dirty, "\t\t"))
                o.extend("\t\t" + c for c in self.settle())
                o.append("\t\tee_call(%s, t);" % args[2:])
                o.append("\t\treturn;")
            o.append("\t}")
            return
        if op == "j":
            lines, dirty = self.emit_sem(dsi, dsm, dirty, "\t")
            o.extend(lines)
            NAR_NOW = after
            if b.kind == "tail":
                assert term.target not in WANTS_RA
                args, dirty = self.pass_args(term.target, dirty)
                o.extend(self.sync(dirty, "\t"))
                o.extend("\t" + c for c in self.settle())
                if term.target in self.gives:
                    o.append("\treturn f_%08X(%s);" % (term.target, args[2:]))
                else:
                    o.append("\t" + ("f_%08X(%s);" % (term.target, args[2:]) if term.target in self.known else
                                     "ee_call(%s, 0x%08Xu);" % (args[2:], term.target)))
                    o.append("\treturn;")
            else:
                o.extend(self.goto(b.start, b.succ[0], dirty, "\t", av2))
            return
        raise NotImplementedError(op)


# addiu daddiu slti sltiu andi ori xori, lui, loads (lb lh lw lbu lhu lwu ld lq)
# sound update (128 voices): once per picture in the game, but 490 times per vblank while a video
# or a file is awaited. Ticks of the EE's counter (294.9 MHz): a quarter of a vblank
NAPS = {0x003BE104: 1470000}

# loops that only yield (RotateThreadReadyQueue) until the I/O processor or the disc has answered:
# (block that tests, block that yields). As for the idle loops, the rest of the slice is left
YIELDS = {(0x00576218, 0x00576210), (0x00576080, 0x00576078), (0x0041286C, 0x0041285C), (0x00412900, 0x004128F0),
          (0x004129DC, 0x004129CC), (0x00412A80, 0x00412A70), (0x00412B10, 0x00412B00)}

# loops that wait for a flag that only an interrupt sets, but count the time as well: all the turns but the last one of the
# slice are done at once. What they leave is the same to the bit: the counter (mfc0 Count adds one for each), the quota
# The game's display lists (NGL): where it waits for the end of one to start the next, and where it takes, or may take, the
# memory of a list that it believes done (every load of the place left in it, 0x0061AD90)
HOOKS = {0x00504774: "ee_list_wait(1);", 0x0050477C: "ee_list_wait(0);",
         0x00519BF4: "ee_list_wait(2);", 0x00519CD8: "ee_list_wait(0);"}  # 2: for the memory of the list before, it has to be really done
HOOKS.update({pc: "ee_list_end();" for pc in (
    0x005177EC, 0x0051932C, 0x004A91B8, 0x004A9444, 0x00509094, 0x005090FC, 0x00509148, 0x00509398, 0x00516A60, 0x005170E0,
    0x0051798C, 0x00519F04, 0x0051A010, 0x0051B0DC)})
HOOKS[0x00410ECC] = "ee_list_free((uint32_t)ee_s->gpr[4].sd[0]);"  # free(), once it is known that there is something to free. Its argument is in the state
HOOKS[0x00379D5C] = "ee_map_points(1);"  # the small map: before it places its points
HOOKS[0x00379DC0] = "ee_map_points(0);"  # and once they are drawn
HOOKS[0x003C2AB4] = "ee_rope(1, f12);"  # a web (a rope of 6 points): before it looks for the walls around it, in a sphere of that radius
HOOKS[0x003C2CE4] = "ee_rope(0, 0.0f);"  # and once its points have been tried against them
HOOKS[0x004FED98] = "if(ee_anim_known((uint32_t)r19, (uint32_t)r4, (uint32_t)r2, (uint32_t)r22)) goto L_004FF190;"  # a block of a movement is about to be opened: it may be known already
HOOKS[0x004FF194] = "ee_anim_done();"  # and once it is open
HOOKS[0x0043235C] = "ee_main_step();"  # the main loop: the clock is read, the time of the turn before is about to be


# Calls that go somewhere else than in the game: ee_webs.h, included in the file where they are
CALLS = {0x003C2AB4: "ee_web_search", 0x003C2B70: "ee_web_contact"}


def hook(pc, out):
    if pc in HOOKS:
        name = HOOKS[pc]  # declared there: the other files stay the same
        if "anim_known" in name:
            out.append("\t{ extern int ee_anim_known(uint32_t, uint32_t, uint32_t, uint32_t); %s }" % name)
            return
        out.append("\t{ extern void %s; %s }" % ("ee_anim_done(void)" if "anim_done" in name else "ee_map_points(int)" if "map" in name else "ee_rope(int, float)" if "rope" in name else "ee_list_wait(int)" if "wait" in name else "ee_list_free(uint32_t)" if "free" in name else "ee_main_step(void)" if "main" in name else "ee_list_end(void)", name))


SPINS = {0x0051786C: """
	/* the end of the picture before (NGL): 0x00612308, for [0x00612318] at most since a2. The two ways through the loop: 23 and 22 ticks */
	if(ee_quota > 46 && ee_hlw(EE_R(0x00612308u)) == 0)
	{
		uint32_t c = (uint32_t)ee_s->cop0[9], lo = (uint32_t)ee_hlw(EE_R(0x0060A890u)), e = c - (uint32_t)r6, most = (uint32_t)ee_hlw(EE_R(0x00612318u));
		int over = c + 1 >= lo;
		uint32_t n = over ? 0xFFFFFFFEu - c : lo - 1 - c, q = over ? (uint32_t)(ee_quota - 1) / 23 : (uint32_t)(ee_quota - 1) / 22;
		most = e < most ? most - 1 - e : 0;
		if(n > most) n = most;
		if(n > q) n = q;
		if(c < 0xFFFFFFF0u)
		{
			ee_s->cop0[9] += n;
			ee_quota -= (int)(over ? n * 23 : n * 22);
		}
	}""", 0x00519BF4: """
	/* the ring where the lists are built (NGL) has no room: until the list before is done (0x00612308, and its place 0x006122F8), for
	   [0x00612318] at most since a3. A turn changes nothing but the counter. Its ways: 46 ticks, one more, four more, two more */
	if(ee_quota > 106 && ee_hlw(EE_R(0x00612308u)) == 0)
	{
		uint32_t turn = (uint32_t)ee_hlw(EE_R(0x006122F0u)), at = (uint32_t)ee_hlw(EE_R(0x006122F4u)) + (uint32_t)r18, size = (uint32_t)ee_hlw(EE_R(0x006122E8u));
		uint32_t turn0 = (uint32_t)ee_hlw(EE_R(0x006122F8u)), at0 = (uint32_t)ee_hlw(EE_R(0x006122FCu)), one = 46;
		if(size < at) at -= size, turn++, one += 4;
		if(turn == turn0) one += 2;
		if(turn == turn0 ? (int32_t)at >= (int32_t)at0 : (int32_t)turn >= (int32_t)turn0)
		{
			uint32_t c = (uint32_t)ee_s->cop0[9], lo = (uint32_t)ee_hlw(EE_R(0x0060A890u)), e = c - (uint32_t)r7, most = (uint32_t)ee_hlw(EE_R(0x00612318u));
			int over = c + 1 >= lo;
			uint32_t n = over ? 0xFFFFFFFEu - c : lo - 2 - c, q; /* the last one of each way is done too */
			one += over;
			q = (uint32_t)(ee_quota - 1) / one;
			most = e < most ? most - 1 - e : 0;
			if(most) most--; /* the last one before it gives up is done: it leaves its numbers on the stack */
			if(n > most) n = most;
			if(n > q) n = q;
			if(c < 0xFFFFFFF0u)
			{
				ee_s->cop0[9] += n;
				ee_quota -= (int)(n * one);
			}
		}
	}"""}

# registers that hold what is left from another use when the program comes here, and that some of the paths from here
# would read as a number or an address: nothing is supposed about them in the function
LEFTOVERS = {0x003D5C7C: {"r3"}, 0x004E3118: {"r12"}}

IDLE_IMM = {0x09, 0x19, 0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x20, 0x21, 0x23, 0x24, 0x25, 0x27, 0x37, 0x1E}
# sll srl sra dsll dsrl dsra dsll32 dsrl32 dsra32 (rt only)
IDLE_SHIFT = {0x00, 0x02, 0x03, 0x38, 0x3A, 0x3B, 0x3C, 0x3E, 0x3F}
# addu subu and or xor nor slt sltu daddu dsubu
IDLE_ALU = {0x21, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2A, 0x2B, 0x2D, 0x2F}


def idle_loop(word, start, end):
    """Block start..end (its delay slot) only waits for something in memory to
    change: no write, no call, and no register carried from one turn to the
    next. Nothing else runs before the end of the slice, so the loop cannot end
    before that either. Wider than Play!'s IsCodeIdleLoopBlock, which misses the
    game's main wait at 00504798 (ld in the delay slot)."""
    if end - 4 < start:
        return False
    t = word(end - 4)
    op, rs, rt = t >> 26, t >> 21 & 31, t >> 16 & 31
    if not (op in (0x04, 0x05, 0x14, 0x15) or op in (0x06, 0x07, 0x16, 0x17) and rt == 0 or op == 1 and rt in (0, 1, 2, 3)):
        return False
    if end + 4 * ((t & 0x7FFF) - (t & 0x8000)) != start:
        return False
    tests = {rs} | ({rt} if op & 7 in (4, 5) else set())
    defs, uses = set(), set()
    for a in list(range(start, end - 4, 4)) + [end - 4, end]:
        w = word(a)
        o, s, t2, d = w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31
        if a == end - 4:
            use, new = tests, set()
        elif w == 0:
            continue
        elif o == 0 and w & 63 in IDLE_SHIFT:
            use, new = {t2}, {d}
        elif o == 0 and w & 63 in IDLE_ALU:
            use, new = {s, t2}, {d}
        elif o == 0x0F:
            use, new = set(), {t2}
        elif o in IDLE_IMM:
            use, new = {s}, {t2}
        else:
            return False
        uses |= use - defs
        defs |= new
    return not (uses & defs - {0}) and bool(tests & defs - {0})


def branch_cond(t):
    rs, rt = R(t.rs), R(t.rt)
    op = t.op.rstrip("l") if t.op not in ("bc1fl", "bc1tl") else t.op[:-1]
    if t.op in ("bltzl", "bgezl", "blezl", "bgtzl", "beql", "bnel"):
        op = t.op[:-1]
    return {"beq": "%s == %s" % (rs, rt), "bne": "%s != %s" % (rs, rt), "blez": "%s <= 0" % rs,
            "bgtz": "%s > 0" % rs, "bltz": "%s < 0" % rs, "bgez": "%s >= 0" % rs,
            "bc1f": "!fcc", "bc1t": "fcc"}[op]


def xfer(d, sm):
    d = (d - sm.cuses - sm.cdefs) | sm.defs
    return d


def reg_key(r):
    order = {"hi": 100, "lo": 101, "hi1": 102, "lo1": 103, "facc": 200, "fcc": 201}
    if r in order:
        return order[r]
    if r.startswith("r"):
        return int(r[1:])
    return 150 + int(r[1:])


def load(r):
    if r.startswith("r"):
        return "%s = s->gpr[%s].sd[0];" % (r, r[1:])
    if r in ("hi", "lo", "hi1", "lo1"):
        return "memcpy(&%s, s->%s, 8);" % (r, r)
    if r == "facc":
        return "facc = ee_f(s->fpacc);"
    if r == "fcc":
        return "fcc = (s->fcsr >> 23) & 1;"
    return "%s = ee_f(s->fpr[%s]);" % (r, r[1:])


def store(r):
    if r in ("r29", "r31"):
        # always an address below 2 GB (the stack, a place to come back to): the upper half in ee_state stays 0
        return "s->gpr[%s].w[0] = (uint32_t)%s;" % (r[1:], r)
    if r.startswith("r"):
        if r in NAR_NOW:
            return "s->gpr[%s].sd[0] = (int64_t)(int32_t)%s;" % (r[1:], r)
        return "s->gpr[%s].sd[0] = %s;" % (r[1:], r)
    if r in ("hi", "lo", "hi1", "lo1"):
        return "memcpy(s->%s, &%s, 8);" % (r, r)
    if r == "facc":
        return "s->fpacc = ee_b(facc);"
    if r == "fcc":
        return "s->fcsr = (s->fcsr & ~0x800000u) | (fcc << 23);"
    return "s->fpr[%s] = ee_b(%s);" % (r[1:], r)


ARG_NAMES = (("r4", "a0"), ("r5", "a1"), ("r6", "a2"))


def proto(e):
    """The function in C"""
    return "%s f_%08X(%s)" % ("uint32_t" if e in FuncGen.gives else "void", e,
                              ", ".join("uint32_t " + a for r, a in ARG_NAMES if r in FuncGen.byreg.get(e, ())) or "void")


def conventions(p, known, live, truth):
    """What goes from function to function in processor registers. Public functions (their address is taken): a0, for all
    of them, since who calls does not know which one it is. The others: those of a0, a1, a2 that they read, always
    narrow; and v0 if it is narrow and somebody wants it, and not in ee_state then. No gap: a function that only
    wants a1 gets it in the first register (struct ee_entry says which it wants)."""
    import eelive
    import eenarrow
    called = {b.target for f in p.funcs.values() for b in f.blocks.values() if b.kind in ("call", "tail")}
    FuncGen.public = public = {e for e in known if e in truth.taken or e not in called}
    for e in known:
        if e in public:
            FuncGen.byreg[e] = ("r4",)
            continue
        nar = eenarrow.regs(truth.into.get(e, 0))
        FuncGen.byreg[e] = tuple(r for r, _ in ARG_NAMES if r in nar and live.live_in[e] & eelive.BIT[r])
    gives = {e for e in known if e not in public and live.back[e] & eelive.BIT["r2"] and "r2" in eenarrow.regs(truth.ret.get(e, 0))
             and not any(b.kind == "dyn" for b in p.funcs[e].blocks.values())}
    tails = [(f.entry, b.target) for f in p.funcs.values() if f.entry in known for b in f.blocks.values() if b.kind == "tail"]
    while True:
        out = {x for t in tails if (t[0] in gives) != (t[1] in gives) for x in t}
        if not gives & out:
            break
        gives -= out
    FuncGen.gives = gives
    print("%d public functions; arguments in registers: %s; v0: %d" % (len(public), " ".join(
        "%s %d" % (r, sum(1 for v in FuncGen.byreg.values() if r in v)) for r, _ in ARG_NAMES), len(gives)))


def closure(p, roots):
    seen = set()
    work = list(roots)
    while work:
        e = work.pop()
        if e in seen:
            continue
        seen.add(e)
        f = p.function(e)
        for b in f.blocks.values():
            if b.kind in ("call", "tail") and b.target is not None and b.target in p.entries:
                work.append(b.target)
    return seen


# The places in the middle where a function goes on once the emulator, or another thread of the game, has had its turn:
# each is one more way in, and the compiler can suppose nothing after it. Few are ever used: they are kept apart, in a
# second version of the function (r_X for f_X, in ee_coderNNN.c, compiled to be small). The table sends there what goes on
# from the middle; the usual version only has its start, a third shorter.
RESUMES = re.compile(r"\tif\(__builtin_expect\(ee_quota < EE_OUT, 0\)\)\n\t\{\n\t\tee_quota = ee_rest;\n\t\tswitch\(ee_at\)\n\t\t\{\n.*?\n\t\t\}\n\t\}\n", re.S)


def split(name, text):
    """-> the usual version, the one that goes on from the middle"""
    usual, n = RESUMES.subn("", text)
    assert n == 1, name
    again, n = re.subn(r"^((?:uint32_t|void) )%s\(" % name, r"\1r_%s(" % name[2:], text, count=1, flags=re.M)
    assert n == 1, name
    return usual, again


def run_file(k):
    return ONE_FILE(k)


def main():
    args = sys.argv[1:]
    elf, outdir = args[0], args[1]
    only = None
    nfiles = 1
    if "--only" in args:
        only = [int(x, 16) for x in args[args.index("--only") + 1].split(",")]
    if "--files" in args:
        nfiles = int(args[args.index("--files") + 1])
    p = Program(elf)
    p.all_functions(load_dyn())
    FuncGen.LEAVE = "--leave" in args
    FuncGen.APART = "--apart" in args # what goes on from the middle on its own (split): 40 % less code to go through, and not faster on the console (2026-12-26)
    import eelive
    import eenarrow
    live = eelive.Live(p)
    truth = eenarrow.Truth(p, live)
    if "--all-stores" not in args:
        FuncGen.lives, FuncGen.truth = live, truth
    p.idle = {b.start for f in p.funcs.values() for b in f.blocks.values()
              if b.kind == "branch" and idle_loop(p.img.word, b.start, b.end)}
    print("%d idle loops:" % len(p.idle), " ".join("%08X" % a for a in sorted(p.idle)))
    # the few that do not follow the rules (start, C++ exceptions, alloca): left to the emulator
    odd = {e for e in p.entries for s in [eesaved.Saved(sys.modules[__name__], p, p.function(e))] if s.bad or s.sp_bad}
    print("%d not translated:" % len(odd), " ".join("%08X" % e for e in sorted(odd)))
    entries = sorted((closure(p, only) if only else set(p.entries)) - odd)
    known = set(entries)
    conventions(p, known, live, truth)
    os.makedirs(outdir, exist_ok=True)
    per = (len(entries) + nfiles - 1) // nfiles
    table = []

    def one_file(k):
        table = []
        chunk = entries[k * per:(k + 1) * per]
        lines = ['#include "ee_funcs.h"', '#include "ee_ops.h"', ""]
        again = list(lines)
        for e in chunk:
            g = FuncGen(p, p.function(e), known)
            name, resume = g.gen()
            if resume and FuncGen.APART:
                usual, r = split(name, "\n".join(g.out))
                lines.append(usual)
                again.append(r)
            else:
                lines.extend(g.out)
            table.append((e, name, resume))
        for l in (lines, again):
            if any("ee_web_" in x for x in l):
                l.insert(2, '#include "ee_webs.h"')
        if FuncGen.APART:
            with open(os.path.join(outdir, "ee_coder%03d.c" % k), "w") as fo:
                fo.write("\n".join(again) + "\n")
        with open(os.path.join(outdir, "ee_code%03d.c" % k), "w") as fo:
            fo.write("\n".join(lines) + "\n")
        return table

    # each file on its own: several processes, that share what has been read so far
    import multiprocessing
    global ONE_FILE
    ONE_FILE = one_file
    with multiprocessing.get_context("fork").Pool(min(nfiles, os.cpu_count() or 1, 8)) as pool:
        for t in pool.imap(run_file, range(nfiles)):
            table.extend(t)
    with open(os.path.join(outdir, "ee_funcs.h"), "w") as fo:
        fo.write("/* generated by ee2c.py */\n#pragma once\n#define EE_TEXT_LO 0x%08Xu\n#define EE_TEXT_HI 0x%08Xu\n#include \"ee_rt.h\"\n" % p.img.text)
        for e, name, res in table:
            fo.write(proto(e) + ";\n")
            if res and FuncGen.APART:
                fo.write(proto(e).replace(" f_", " r_") + ";\n")
    with open(os.path.join(outdir, "ee_table.c"), "w") as fo:
        fo.write('/* generated by ee2c.py: native entries and resume points, sorted */\n#include "ee_funcs.h"\n')
        # a start wins over a place in the middle of another function: one entry for each address
        pts = {r: (r, ("r" if FuncGen.APART else "f") + name[1:], r) for e, name, res in table for r in res}
        pts.update((e, (e, name, 0)) for e, name, _ in table)
        pts = sorted(pts.values())
        fo.write("const struct ee_entry ee_entries[] = {\n")
        for a, name, at in pts:
            e = int(name[2:], 16)
            fo.write("\t{0x%08Xu, (ee_fn)%s, 0x%08Xu, %d},\n" % (a, name, at, (e not in FuncGen.public) | (e in FuncGen.gives) << 1 |
                                                                  sum(4 << k for k, (r, _) in enumerate(ARG_NAMES) if r in FuncGen.byreg[e])))
        fo.write("};\nconst unsigned ee_nentries = %d;\n" % len(pts))
        # the host checks that guest RAM holds this code before running it
        t0, t1 = p.img.text
        h = 0xcbf29ce484222325
        for x in range(t0, t1, 4):
            h = ((h ^ p.img.word(x)) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
        fo.write("const uint32_t ee_text_lo = 0x%08Xu, ee_text_hi = 0x%08Xu;\n" % (t0, t1))
        fo.write("const uint64_t ee_text_hash_expected = 0x%016Xull;\n" % h)
    print("%d functions in %d file(s), %d entry points" % (len(entries), nfiles, len(table)))
    made = "".join(open(f).read() for f in glob.glob(os.path.join(outdir, "ee_code*.c")))
    for pc, text in HOOKS.items():
        if not re.search(r"/\* %08X [^\n]*\n[^\n]*%s" % (pc, re.escape(text)), made):
            sys.exit("%08X: %s was not placed" % (pc, text))


if __name__ == "__main__":
    main()
