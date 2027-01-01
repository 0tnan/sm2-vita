"""Translate a VU1 microprogram to C with NEON intrinsics (see vu_rt.h).

Usage: python3 -I vu2c.py <micro.bin> <out.c> <entry_hex> [entry_hex...]

Static translation, in the spirit of a VU recompiler:
- every reachable instruction pair becomes straight C; branches become goto,
  with the VU's branch delay slot;
- VF registers live in local float32x4_t variables, VI in int32 locals;
- the VU pipeline is resolved at translation time. Issue cycles are computed
  per block (stalls on FMAC results, 4 cycles; Q 7/13; P 12), and every read
  of the MAC flag, CLIP flag, Q or P picks the value produced by the right
  earlier instruction ("flag instances"). Unused instances are left to the C
  compiler's dead code elimination. At block boundaries the pipeline is
  assumed drained: pending results are committed.
"""
import json
import struct
import os
import sys

sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
from vudis import BRANCHES, decode_lower, decode_upper, fmt_lower, fmt_upper  # noqa: E402

# VU2C_EXIT=file: a JSON list of what the programs that may follow read before they write it (vuexit.py), one name for
# each lane ("vf12.w", "acc.x", "vi3", "MAC"...). The rest is not kept: a lane that nothing reads any more may hold
# anything, and a write to the other lanes need not spare it.
EXIT = os.environ.get("VU2C_EXIT")
FIELD = "xyzw"
BCM = ["BCX", "BCY", "BCZ", "BCW"]
LAT_FMAC = 4
PLAY_CLAMP = bool(__import__("os").environ.get("VU2C_PLAY_CLAMP"))  # VU2C_PLAY_CLAMP=1: Play!-style operand clamping
# VU2C_END=1cd8[,...]: pairs that end the program (as with the E bit), e.g. the return point of an
# inlined subroutine translated on its own
END_AT = {int(x, 16) for x in __import__("os").environ.get("VU2C_END", "").split(",") if x}
# VU2C_CLAMP_REGS=vf1,vf12,acc: with VU2C_PLAY_CLAMP, only the operands read from these registers (clampsites.py: where the
# captures show a value that the clamping changes, and every other read of the same registers)
CLAMP_REGS = [x for x in os.environ.get("VU2C_CLAMP_REGS", "").split(",") if x]
FAST = os.environ.get("VU2C_FAST", "1") != "0"  # a second version of the loops, see Gen.plan_loop
STALL_EFU = os.environ.get('VU2C_PLAY_EFU') != '1'  # the console: a new EFU op waits for the one before, whose result arrives in P. Play! (VU2C_PLAY_EFU=1) loses it:
                   # wrong centres in the fans of the shadow volumes (2941249395)
LAT_Q = {"DIV": 7, "SQRT": 7, "RSQRT": 13}
LAT_P = {"ERCPR": 11, "ESQRT": 11, "ERSQRT": 17, "ESADD": 10, "ERSADD": 17, "ELENG": 17,
         "ERLENG": 23, "ESUM": 11, "EATAN": 53, "EATANxy": 53, "EATANxz": 53, "ESIN": 28, "EEXP": 43}
SYNC_P = ("ESADD", "ERSADD", "ELENG", "ERLENG", "ESUM")  # Play!: SyncPipeline(P) first
FLAG_OPS = ("ADD", "SUB", "MUL", "MADD", "MSUB", "OPMULA", "OPMSUB")


def dmask(word):
    return (word >> 21) & 15  # x=8 y=4 z=2 w=1


def fields(m):
    return [i for i in range(4) if m & (8 >> i)]


def uop_flags(u):
    """does it set the MAC flags? None: no upper instruction"""
    op = u["op"]
    return None if op == "NOP" else any(op.startswith(x) for x in FLAG_OPS) and not op.startswith(("MAX", "MINI"))


def vf(n):
    return "VF0" if n == 0 else "vf%d" % n


def vi(n):
    return "0" if n == 0 else "vi%d" % n


class Gen:
    hooks = set()
    fast = None  # in the second version of a loop: what plan_loop says
    def __init__(self, code, entries):
        self.code = code
        self.entries = entries
        self.out = []
        self.n = 0
        self.decls = []

    def pair(self, pc):
        lo, up = struct.unpack_from("<II", self.code, pc)
        u = decode_upper(up)
        if pc in END_AT:
            u = dict(u, E=1)  # treated as an end (E bit) to translate a piece of a program
        l = None if u["I"] else decode_lower(lo)
        return lo, up, u, l

    # ---- control flow -------------------------------------------------
    def explore(self):
        # VU2C_JR="hex,hex": extra JR targets (data-driven jumps)
        extra = [int(x, 16) for x in os.environ.get("VU2C_JR", "").split(",") if x]
        seen, labels, work = set(), set(self.entries) | set(extra), list(self.entries) + extra
        self.dyn_targets = set(extra)
        while work:
            pc = work.pop()
            while pc not in seen and pc + 8 <= len(self.code):
                seen.add(pc)
                _, _, u, l = self.pair(pc)
                if u["E"]:
                    seen.add(pc + 8)
                    break
                if l and l["op"] in BRANCHES:
                    seen.add(pc + 8)
                    if l["op"] in ("JR", "JALR"):
                        pass  # targets: link addresses, added below
                    else:
                        t = pc + 8 + l["imm11"] * 8
                        labels.add(t)
                        work.append(t)
                    if l["op"] in ("BAL", "JALR"):
                        labels.add(pc + 16)
                        self.dyn_targets.add(pc + 16)
                        work.append(pc + 16)
                    if l["op"] in ("B", "BAL", "JR", "JALR"):
                        break
                    pc += 16  # fall-through after the delay slot
                    continue
                pc += 8
        self.seen, self.labels = seen, labels

    # ---- what is still to be read ------------------------------------------
    def liveness(self):
        """self.live[node]: lanes read after this pair, before they are written. A node is a pair, or ("d", pc) for the
        copy of a delay slot that comes with its branch."""
        import vulive
        if not hasattr(self, "live_exit"):
            self.live_exit = frozenset(json.load(open(EXIT))) if EXIT else vulive.ALL
        bits = {}
        def mask(names):
            m = 0
            for n in names:
                m |= 1 << bits.setdefault("MAC" if n == "STATUS" else n, len(bits))
            return m
        everything = mask(vulive.ALL)
        at_exit = mask(self.live_exit)
        # a jump that depends on data: the JIT goes on from a place that is not translated
        at_miss = everything if os.environ.get("VU2C_JR") else at_exit
        rw, succ = {}, {}
        for pc in self.seen:
            _, _, u, l = self.pair(pc)
            R, W = vulive.upper_rw(u)
            lr, lw = (set(), {"I"}) if u["I"] else vulive.lower_rw(l)
            if uop_flags(u) is False:
                W = W - {"MAC", "STATUS"}
            rw[pc] = mask(R | lr), mask((W | lw) - {"STATUS", "CLIP"}), l, u
        # what no instruction here writes still is in s->vf at the end
        ever = 0
        for pc in self.seen:
            ever |= rw[pc][1]
        self.ever = ever
        vectors = mask([n for n in vulive.ALL if n.startswith(("vf", "acc"))])
        exits = {"EXIT": at_exit & (ever | ~vectors), "MISS": at_miss & (ever | ~vectors)}
        for pc in self.seen:
            _, _, l, u = rw[pc]
            if u["E"]:
                succ[pc], succ["d", pc + 8] = [("d", pc + 8)], ["EXIT"]
            elif l and l["op"] in BRANCHES:
                t = pc + 8 + l["imm11"] * 8
                succ[pc] = [("d", pc + 8)]
                succ.setdefault(("d", pc + 8), [])
                succ["d", pc + 8] += [t] if l["op"] in ("B", "BAL") else sorted(self.dyn_targets) + ["MISS"] if l["op"] in ("JR", "JALR") else [t, pc + 16]
            else:
                succ[pc] = [pc + 8] if pc + 8 in self.seen else ["EXIT"]
        at = {n: 0 for n in succ}
        after = dict(at)
        order = sorted(succ, key=lambda n: -(n[1] + 0.5 if isinstance(n, tuple) else n))
        changed = True
        while changed:
            changed = False
            for n in order:
                out = 0
                for x in succ[n]:
                    out |= exits[x] if x in exits else at.get(x, everything)
                R, W = rw[n[1] if isinstance(n, tuple) else n][:2]
                new = (out & ~W) | R
                after[n] = out
                if new != at[n]:
                    at[n], changed = new, True
        self.bits, self.after, self.before = bits, after, at
        self.written = {r for r in range(1, 32)} & {int(n[2:].split(".")[0]) for pc in self.seen for n in self.names(rw[pc][1]) if n.startswith("vf")}
        self.at_entry = 0
        for x in self.entries:
            self.at_entry |= at[x]
        self.at_exit = at_exit | (at_miss if any(rw[pc][2] and rw[pc][2]["op"] in ("JR", "JALR") for pc in self.seen) else 0)

    def names(self, mask):
        return [n for n, b in self.bits.items() if mask >> b & 1]

    def lanes(self, mask, reg):
        """as a field mask (x = 8)"""
        return sum(8 >> i for i in range(4) if mask >> self.bits.get("%s.%s" % (reg, FIELD[i]), 1000) & 1)

    def assign(self, target, m, expr, upper=None):
        """write the lanes m; upper: (register, lanes) that the upper instruction writes after this"""
        if EXIT:
            live = self.lanes(self.now, target)
            if upper and upper[0] == target:
                live &= ~upper[1]
            if not live & m:
                return
            keep = live & ~m
            if not keep:
                m = 15
            elif not keep & 12:
                m |= 12
            elif not keep & 3:
                m |= 3
        self.emit("      %s = %s;" % (target, expr if m == 15 else "VU_SEL(%d, %s, %s)" % (m, expr, target)))

    # ---- registers read/written (for the stall model) -------------------
    def upper_regs(self, u):
        op, m = u["op"], dmask(u["raw"])
        reads, write = [], None
        if op == "NOP":
            return reads, write
        if op == "CLIP":
            return [(u["fs"], 0b1110), (u["ft"], 0b0001)], None
        if op.startswith(("ITOF", "FTOI")) or op == "ABS":
            return [(u["fs"], m)], (u["ft"], m)
        reads.append((u["fs"], m))
        if "bc" in u:
            reads.append((u["ft"], 8 >> u["bc"]))
        elif not op.endswith(("q", "i")):
            reads.append((u["ft"], m))
        acc_dest = op.endswith(("A", "Abc", "Aq", "Ai")) or op == "OPMULA"
        write = None if acc_dest else (u["fd"], m)
        return reads, write

    def lower_regs(self, l):
        op = l["op"]
        m = dmask(l["raw"])
        if op in ("SQ", "SQI", "SQD"):
            return [(l["fs"], m)], None
        if op in ("LQ", "LQI", "LQD", "MFIR", "MFP", "RNEXT", "RGET"):
            return [], (l["ft"], m)
        if op in ("MOVE",):
            return [(l["fs"], m)], (l["ft"], m)
        if op == "MR32":
            rot = ((m << 1) | (m >> 3)) & 15  # ft.x <- fs.y ...
            return [(l["fs"], rot)], (l["ft"], m)
        if op in ("DIV", "RSQRT"):
            return [(l["fs"], 8 >> l["fsf"]), (l["ft"], 8 >> l["ftf"])], None
        if op == "SQRT":
            return [(l["ft"], 8 >> l["ftf"])], None
        if op in ("MTIR", "RINIT", "RXOR") or op in LAT_P:
            return [(l["fs"], 8 >> l["fsf"])], None
        return [], None

    # ---- code generation --------------------------------------------
    def emit(self, s):
        self.out.append(s)

    def new(self, prefix, ctype=None):
        self.n += 1
        name = "%s%d" % (prefix, self.n)
        if ctype and not self.fast:
            self.decls.append("  %s %s;" % (ctype, name))
        return name

    def reset_pipe(self):
        self.cycle = -1
        self.ready = {}           # (reg, field) -> cycle
        self.q_busy = 0
        self.p_busy = 0
        self.mac_inst = []        # (visible cycle, var)
        self.clip_inst = []
        self.q_inst = []
        self.p_inst = []
        self.clip_chain = "clip"
        self.I_val = None         # value of I when known

    def pick(self, insts, t, base):
        best = base
        for vis, var in insts:
            if vis <= t:
                best = var
        return best

    def commit(self):
        if self.mac_inst:
            self.emit("    mac = %s;" % self.mac_inst[-1][1])
        if self.clip_inst:
            self.emit("    clip = %s;" % self.clip_inst[-1][1])
        # Q/P as in Play!: one held value per pipe, delivered by the first read
        # at or after its arrival; arrival times carried to the next block
        if self.cycle >= 0:
            self.emit("    q_arr -= %d; p_arr -= %d;" % (self.cycle + 1, self.cycle + 1))

    def mac_at(self, t, signs=False):
        var = self.pick(self.mac_inst, t, "mac")
        if not self.fast:
            return var
        self.fast["reads_mac"] |= var == "mac"
        return "%s(v_%s, 0x%02x)" % ("vu_mac_s" if signs else "vu_mac", var, self.fast["mac_last"] if var == "mac" else self.fast["mac"][var])

    def upper_expr(self, u, t):
        """C expression of the upper result (or None), whether it writes ACC."""
        op = u["op"]
        fs, ft = vf(u["fs"]), vf(u["ft"])
        if "bc" in u:
            src = "%s(%s)" % (BCM[u["bc"]], ft)
        elif op.endswith("q"):
            src = "vdupq_n_f32(q_arr <= %d ? (q = q_hold) : q)" % t
            if self.fast and self.fast["q"] is not None:
                src = "vdupq_n_f32(%s)" % ("q = q_hold" if self.fast["q"] <= t else "q")
        elif op.endswith("i"):
            src = "vdupq_n_f32(I)" if self.I_val is None else "vdupq_n_f32(vu_f(0x%08x))" % self.I_val
        else:
            src = ft
        base = op.replace("bc", "")
        expand = "bc" in u or base.endswith(("q", "i"))
        if base.endswith(("q", "i")):
            base = base[:-1]
        if PLAY_CLAMP:
            # Play!'s operand clamping (VUShared.cpp): +/-inf and NaN -> +/-FLT_MAX
            cfs, cft = {"ADD": (1, 0), "MADD": (1, expand), "MADDA": (1, 1), "SUB": (1, 1),
                        "MUL": (1, 1), "MULA": (1, 0)}.get(base, (0, 0))
            if CLAMP_REGS:
                cfs = cfs and fs in CLAMP_REGS
                cft = cft and (("Q" if op.endswith("q") else "I" if op.endswith("i") else ft) in CLAMP_REGS)
            if cfs:
                fs = "vu_clampf(%s)" % fs
            if cft:
                src = "vu_clampf(%s)" % src
        # the second operand when it is known, the field that it is
        known = self.I_val if op.endswith("i") else (0, 0, 0, 0x3F800000)[u["bc"]] if "bc" in u and u["ft"] == 0 else None
        lane = u["bc"] if FAST and "bc" in u and not src.startswith("vu_clampf") else None
        acc = base.endswith("A") and base not in ("MADD",) or base == "OPMULA"
        if base in ("ADDA", "SUBA", "MULA", "MADDA", "MSUBA"):
            base = base[:-1]
        if base == "ADD":
            e = "vaddq_f32(%s, %s)" % (fs, src)
        elif base == "SUB":
            e = "vsubq_f32(%s, %s)" % (fs, src)
        elif base == "MUL":
            e = "vmulq_f32(%s, %s)" % (fs, src)
            if lane is not None and known is None:
                e = "VU_MULL(%s, %s, %d)" % (fs, ft, lane)
        elif base == "MADD":
            e = "vmlaq_f32(acc, %s, %s)" % (fs, src)
            if lane is not None and known is None:
                e = "VU_MLAL(acc, %s, %s, %d)" % (fs, ft, lane)
            elif lane is not None and known == 0x3F800000:
                e = "vaddq_f32(acc, %s)" % fs
        elif base == "MSUB":
            e = "vmlsq_f32(acc, %s, %s)" % (fs, src)
            if lane is not None and known is None:
                e = "VU_MLSL(acc, %s, %s, %d)" % (fs, ft, lane)
        elif base == "MAX":
            e = fs if fs == src else "vu_max(%s, %s)" % (fs, src)
            if FAST and fs != src and (fs == "VF0" or known is not None and known < 0x80000000):
                e = "VU_SMAX(%s, %s)" % (fs, src)
        elif base == "MINI":
            e = fs if fs == src else "vu_min(%s, %s)" % (fs, src)
            if FAST and fs != src and (fs == "VF0" or known is not None and known < 0x80000000):
                e = "VU_SMIN(%s, %s)" % (fs, src)
        elif op.startswith("FTOI"):
            n = int(op[4:])
            conv = "vcvtq_s32_f32(%s)" % fs if n == 0 else "vcvtq_n_s32_f32(%s, %d)" % (fs, n)
            e = "vreinterpretq_f32_s32(%s)" % conv
        elif op.startswith("ITOF"):
            n = int(op[4:])
            src_i = "vreinterpretq_s32_f32(%s)" % fs
            e = "vcvtq_f32_s32(%s)" % src_i if n == 0 else "vcvtq_n_f32_s32(%s, %d)" % (src_i, n)
        elif op == "ABS":
            e = "vabsq_f32(%s)" % fs
        elif base in ("OPMULA", "OPMSUB"):
            # outer product: x = fs.y*ft.z, y = fs.z*ft.x, z = fs.x*ft.y
            yzx = "vcombine_f32(vext_f32(vget_low_f32(%s), vget_high_f32(%s), 1), vget_low_f32(%s))" % (fs, fs, fs)
            zxy = "vcombine_f32(vzip_f32(vget_high_f32(%s), vget_low_f32(%s)).val[0], vext_f32(vget_low_f32(%s), vget_low_f32(%s), 1))" % (ft, ft, ft, ft)
            e = ("vmulq_f32(%s, %s)" if base == "OPMULA" else "vmlsq_f32(acc, %s, %s)") % (yzx, zxy)
        else:
            raise NotImplementedError(op)
        return e, acc

    def flush_kick(self):
        if self.kick:
            self.emit("      s->kicks[s->nkick++ & 63] = %s;" % self.kick)
        self.kick = None

    def gen_pair(self, pc, slot=False):
        """the packet of an XGKICK leaves once the next pair is done"""
        self.kick_new = None
        r = self.gen_pair_(pc, slot)
        self.flush_kick()
        self.kick = self.kick_new
        return r

    def gen_pair_(self, pc, slot):
        lo, up, u, l = self.pair(pc)
        self.now = self.after.get(("d", pc) if slot else pc, 0) if EXIT else 0
        # ---- timing
        reads, write = self.upper_regs(u)
        lreads, lwrite = self.lower_regs(l) if l else ([], None)
        t = self.cycle + 1
        for r, m in reads + lreads:
            if r == 0:
                continue
            for f in fields(m):
                t = max(t, self.ready.get((r, f), 0))
        lop = l["op"] if l else None
        if lop in SYNC_P:
            t = max(t, self.p_busy)
        if lop in LAT_P and STALL_EFU:
            t = max(t, self.p_busy)
        if lop == "WAITP":
            t = max(t, self.p_busy)
        self.cycle = t

        self.emit("    /* %04x c%-3d %-40s %s */" % (
            pc, t, fmt_upper(u),
            ("loi 0x%08x" % lo) if u["I"] else fmt_lower(l, pc)))
        self.emit("    {")
        self.emit("      VU_TRACE(0x%04x);" % pc)
        # Play! flushes the Q pipe (DIV, SQRT, RSQRT, WAITQ) or syncs the P pipe
        # (WAITP, ESADD...) before the pair's upper instruction reads Q
        if lop in LAT_Q or lop == "WAITQ":
            self.emit("      q = q_hold;")
        if lop in SYNC_P or lop == "WAITP" or (lop in LAT_P and STALL_EFU):
            self.emit("      p = p_hold;")
        # ---- upper: compute into a temporary
        uop = u["op"]
        utmp = utarget = None
        if uop not in ("NOP",):
            if uop == "CLIP":
                var = self.new("clip_", "uint32_t")
                self.emit("      %s = vu_clip(%s, %s, %s);" % (var, self.clip_chain, vf(u["fs"]), vf(u["ft"])))
                self.clip_chain = var
                self.clip_inst.append((t + LAT_FMAC, var))
                self.emit("      (void)%s;" % var)
            else:
                e, acc = self.upper_expr(u, t)
                utmp = self.new("u")
                self.emit("      float32x4_t %s = %s;" % (utmp, e))
                sets_flags = any(uop.startswith(x) for x in FLAG_OPS) and not uop.startswith(("MAX", "MINI"))
                if sets_flags:
                    m = dmask(u["raw"])
                    var = self.new("mac_", "uint32_t")
                    if self.fast:  # worked out where it is read, and at the end of the loop
                        self.fast["mac"][var] = m | (m << 4)
                        self.emit("      v_%s = %s;" % (var, utmp))
                    else:
                        self.emit("      %s = vu_mac(%s, 0x%02x);" % (var, utmp, m | (m << 4)))
                        self.emit("      (void)%s;" % var)
                    self.mac_inst.append((t + LAT_FMAC, var))
                utarget = "acc" if acc else (vf(u["fd"]) if write else None)
                if uop.startswith(("ITOF", "FTOI")) or uop == "ABS":
                    utarget = vf(u["ft"])
        self.upper_write = (utarget, dmask(u["raw"])) if utmp else None
        # ---- lower
        branch = None
        if u["I"]:
            self.emit("      float newI = vu_f(0x%08x);" % lo)
        elif l:
            branch = self.gen_lower(l, pc, t)
        # ---- commit upper (wins over a lower write to the same register)
        if utmp and utarget and utarget != "VF0":
            self.assign(utarget, dmask(u["raw"]), utmp)
        if u["I"]:
            self.emit("      I = newI;")
            if FAST:
                self.I_val = lo
        self.emit("    }")
        # ---- writes become ready
        for r, m in ([write] if write else []) + ([lwrite] if lwrite else []):
            for f in fields(m):
                self.ready[(r, f)] = t + LAT_FMAC
        return u, l, branch

    def gen_lower(self, l, pc, t):
        op = l["op"]
        m = dmask(l["raw"])
        fsv, ftv = vf(l["fs"]), vf(l["ft"])

        def wvf(target, expr):
            if target == "VF0":
                return
            self.assign(target, m, expr, self.upper_write)

        def wvi(n, expr):
            if n:
                step = self.fast and self.fast["pointers"].get(n)
                if step == "loaded":
                    self.emit("      vi%d = (int16_t)(%s);" % (n, expr))
                    self.emit("      m%d = mem + ((vi%d & 0x3FF) << 2);" % (n, n))
                elif step:
                    d = self.fast["steps"][pc]
                    self.emit("      vi%d += %d; m%d += %d;" % (n, d, n, d * 4))
                else:
                    self.emit("      vi%d = (int16_t)(%s);" % (n, expr))

        def pointer(reg, off):
            """in the second version of a loop, for the registers that allow it"""
            return "(m%d + %d)" % (reg, off * 4) if self.fast and reg in self.fast["pointers"] else None

        def load(reg, off):
            p = pointer(reg, off)
            return "VU_LOAD(%s)" % p if p else "VU_LQ(mem, %s + %d)" % (vi(reg), off)

        def store(reg, off, src):
            addr, p = "%s + %d" % (vi(reg), off), pointer(reg, off)
            self.emit("      VU_NOTE_ST(0x%04x, %s);" % (pc, addr))
            if m == 15:
                self.emit("      VU_STORE(%s, %s);" % (p, src) if p else "      vst1q_f32(VU_PTR(mem, %s), %s);" % (addr, src))
            else:
                self.emit("      { float* p_ = %s;" % ("(float*)%s" % p if p else "VU_PTR(mem, %s)" % addr))
                left = m
                if FAST and m & 12 == 12:
                    self.emit("        vst1_f32(p_, vget_low_f32(%s));" % src)
                    left &= 3
                if FAST and m & 3 == 3:
                    self.emit("        vst1_f32(p_ + 2, vget_high_f32(%s));" % src)
                    left &= 12
                for f in fields(left):
                    self.emit("        vst1q_lane_f32(p_ + %d, %s, %d);" % (f, src, f))
                self.emit("      }")

        if op == "LQ":
            wvf(ftv, load(l["is_"], l["imm11"]))
        elif op == "SQ":
            store(l["it"], l["imm11"], fsv)
        elif op == "LQI":
            wvf(ftv, load(l["is_"], 0))
            wvi(l["is_"], "%s + 1" % vi(l["is_"]))
        elif op == "LQD":
            wvi(l["is_"], "%s - 1" % vi(l["is_"]))
            wvf(ftv, load(l["is_"], 0))
        elif op == "SQI":
            store(l["it"], 0, fsv)
            wvi(l["it"], "%s + 1" % vi(l["it"]))
        elif op == "SQD":
            wvi(l["it"], "%s - 1" % vi(l["it"]))
            store(l["it"], 0, fsv)
        elif op in ("ILW", "ILWR"):
            f = fields(m)[0]
            off = l["imm11"] if op == "ILW" else 0
            p = pointer(l["is_"], off)
            wvi(l["it"], "VU_LOAD16(%s + %d)" % (p, f) if p else "mem[((((%s + %d) & 0x3FF)) << 2) + %d] & 0xFFFF" % (vi(l["is_"]), off, f))
        elif op in ("ISW", "ISWR"):
            off = l["imm11"] if op == "ISW" else 0
            p = pointer(l["is_"], off)
            for f in fields(m):
                self.emit("      %s = (uint32_t)%s & 0xFFFF;" % (
                    "%s[%d]" % (p, f) if p else "mem[((((%s + %d) & 0x3FF)) << 2) + %d]" % (vi(l["is_"]), off, f), vi(l["it"])))
        elif op == "IADDIU":
            wvi(l["it"], "%s + %d" % (vi(l["is_"]), l["imm15"]))
        elif op == "ISUBIU":
            wvi(l["it"], "%s - %d" % (vi(l["is_"]), l["imm15"]))
        elif op == "IADDI":
            wvi(l["it"], "%s + %d" % (vi(l["is_"]), l["imm5"]))
        elif op in ("IADD", "ISUB", "IAND", "IOR"):
            sym = {"IADD": "+", "ISUB": "-", "IAND": "&", "IOR": "|"}[op]
            wvi(l["id_"], "%s %s %s" % (vi(l["is_"]), sym, vi(l["it"])))
        elif op == "MOVE":
            wvf(ftv, fsv)
        elif op == "MR32":
            wvf(ftv, "vextq_f32(%s, %s, 1)" % (fsv, fsv))
        elif op == "MFIR":
            if FAST and m in (8, 4, 2, 1) and ftv != "VF0" and EXIT and self.lanes(self.now, ftv) & ~m:
                if self.lanes(self.now, ftv) & m and not (self.upper_write and self.upper_write[0] == ftv):
                    self.emit("      %s = vreinterpretq_f32_s32(vsetq_lane_s32(%s, vreinterpretq_s32_f32(%s), %d));" % (ftv, vi(l["is_"]), ftv, fields(m)[0]))
                    return None
            wvf(ftv, "vreinterpretq_f32_s32(vdupq_n_s32(%s))" % vi(l["is_"]))
        elif op == "MTIR":
            wvi(l["it"], "vgetq_lane_u32(vreinterpretq_u32_f32(%s), %d) & 0xFFFF" % (fsv, l["fsf"]))
        elif op in LAT_Q:
            var = self.new("q_", "float")
            if op == "DIV":
                # VU (and Play!): a zero divisor (exponent 0) gives +/-FLT_MAX, sign = xor of the signs
                e = "vu_div(VU_GET(%s, %d), VU_GET(%s, %d))" % (fsv, l["fsf"], ftv, l["ftf"])
                if fsv == "VF0" and l["fsf"] == 3:
                    e = "vu_div1(VU_GET(%s, %d))" % (ftv, l["ftf"])
            elif op == "SQRT":
                e = "__builtin_sqrtf(__builtin_fabsf(VU_GET(%s, %d)))" % (ftv, l["ftf"])
            else:
                e = "VU_GET(%s, %d) / __builtin_sqrtf(__builtin_fabsf(VU_GET(%s, %d)))" % (
                    fsv, l["fsf"], ftv, l["ftf"])
            self.emit("      %s = %s; (void)%s;" % (var, e, var))
            self.emit("      q_hold = %s; q_arr = %d;" % (var, t + LAT_Q[op]) if not self.fast else "      q_hold = %s;" % var)
            if self.fast:
                self.fast["q"] = t + LAT_Q[op]
            self.q_busy = t + LAT_Q[op]
            self.q_inst.append((t + LAT_Q[op], var))
        elif op in ("WAITQ", "WAITP"):
            pass
        elif op == "ERCPR":
            var = self.new("p_", "float")
            self.emit("      %s = 1.0f / VU_GET(%s, %d); (void)%s;" % (var, fsv, l["fsf"], var))
            # no sync in Play!: a result still in flight is lost
            self.emit("      p_hold = %s; p_arr = %d;" % (var, t + LAT_P[op]))
            self.p_busy = t + LAT_P[op]
            self.p_inst.append((t + LAT_P[op], var))
        elif op == "ELENG":
            # Play!: sqrt(x*x + (y*y + z*z))
            var = self.new("p_", "float")
            self.emit("      %s = __builtin_sqrtf(VU_GET(%s, 0) * VU_GET(%s, 0) + (VU_GET(%s, 1) * VU_GET(%s, 1) + VU_GET(%s, 2) * VU_GET(%s, 2))); (void)%s;" % (var, fsv, fsv, fsv, fsv, fsv, fsv, var))
            self.emit("      p_hold = %s; p_arr = %d;" % (var, t + LAT_P[op]))
            self.p_busy = t + LAT_P[op]
            self.p_inst.append((t + LAT_P[op], var))
        elif op == "ERLENG":
            var = self.new("p_", "float")
            self.emit("      %s = 1.0f / __builtin_sqrtf(VU_GET(%s, 0) * VU_GET(%s, 0) + (VU_GET(%s, 1) * VU_GET(%s, 1) + VU_GET(%s, 2) * VU_GET(%s, 2))); (void)%s;" % (var, fsv, fsv, fsv, fsv, fsv, fsv, var))
            self.emit("      p_hold = %s; p_arr = %d;" % (var, t + LAT_P[op]))
            self.p_busy = t + LAT_P[op]
            self.p_inst.append((t + LAT_P[op], var))
        elif op in ("RINIT", "RXOR"):
            self.emit("      s->pad[1] = (vgetq_lane_u32(vreinterpretq_u32_f32(%s), %d)%s) & 0x7FFFFF;" % (fsv, l["fsf"], " ^ s->pad[1]" if op == "RXOR" else ""))
        elif op in ("RNEXT", "RGET"):
            if op == "RNEXT":
                self.emit("      s->pad[1] = (s->pad[1] << 1 ^ (s->pad[1] >> 4 & 1) ^ (s->pad[1] >> 22 & 1)) & 0x7FFFFF;")
            wvf(ftv, "vreinterpretq_f32_u32(vdupq_n_u32(s->pad[1] | 0x3F800000))")
        elif op == "FSSET":
            pass  # sticky bits only: a program that reads them is refused (FSAND...)
        elif op == "MFP":
            wvf(ftv, "vdupq_n_f32(p_arr <= %d ? (p = p_hold) : p)" % t)
        elif op in ("FMAND", "FMOR", "FMEQ"):
            mac = self.mac_at(t)
            e = {"FMAND": "%s & (%s & 0xFFFF)", "FMOR": "%s | (%s & 0xFFFF)",
                 "FMEQ": "%s == (%s & 0xFFFF)"}[op] % (mac, vi(l["is_"]))
            wvi(l["it"], e)
        elif op in ("FSAND", "FSOR", "FSEQ"):
            # status flag Z (bit 0) / S (bit 1) = any MAC Z / S bit of the same
            # instruction; the sticky and O/U/I/D bits are not modelled
            imm = l["imm12"]
            if imm & ~3:
                raise NotImplementedError("%s 0x%03x at %04x: only Z/S modelled" % (op, imm, pc))
            mac = self.mac_at(t, op == "FSAND" and imm == 2)
            st = "((%s & 0x0F) ? 1u : 0u) | ((%s & 0xF0) ? 2u : 0u)" % (mac, mac)
            if op == "FSAND" and imm == 2:
                st = "(%s & 0xF0) ? 2u : 0u" % mac
            e = {"FSAND": "(%s) & 0x%03x" % (st, imm), "FSOR": "(%s) | 0x%03x" % (st, imm),
                 "FSEQ": "(%s) == 0x%03x" % (st, imm)}[op]
            wvi(l["it"], e)
        elif op in ("FCAND", "FCOR", "FCEQ"):
            c = self.pick(self.clip_inst, t, "clip")
            imm = l["imm24"]
            e = {"FCAND": "(%s & 0x%06x) != 0" % (c, imm),
                 "FCOR": "((%s | 0x%06x) & 0xFFFFFF) == 0xFFFFFF" % (c, imm),
                 "FCEQ": "(%s & 0xFFFFFF) == 0x%06x" % (c, imm)}[op]
            wvi(1, e)
        elif op == "FCGET":
            wvi(l["it"], "%s & 0xFFF" % self.pick(self.clip_inst, t, "clip"))
        elif op == "FCSET":
            var = self.new("clip_", "uint32_t")
            self.emit("      %s = 0x%06x;" % (var, l["imm24"]))
            self.clip_chain = var
            self.clip_inst.append((t + LAT_FMAC, var))
        elif op == "XGKICK":
            var = self.new("kick_", "uint32_t")
            self.emit("      %s = (uint32_t)%s & 0xFFFF;" % (var, vi(l["is_"])))
            self.kick_new = var
        elif op == "XTOP":
            wvi(l["it"], "s->top")
        elif op == "XITOP":
            wvi(l["it"], "s->itop")
        elif op in BRANCHES:
            tgt = pc + 8 + l["imm11"] * 8
            if op == "B":
                return ("goto", tgt)
            if op == "BAL":
                wvi(l["it"], str((pc + 16) // 8))
                return ("goto", tgt)
            if op in ("JR", "JALR"):
                self.emit("      jr = (uint32_t)%s * 8;" % vi(l["is_"]))
                if op == "JALR":
                    wvi(l["it"], str((pc + 16) // 8))
                return ("jr", None)
            cond = {"IBEQ": "%s == %s" % (vi(l["it"]), vi(l["is_"])),
                    "IBNE": "%s != %s" % (vi(l["it"]), vi(l["is_"])),
                    "IBLTZ": "%s < 0" % vi(l["is_"]), "IBGTZ": "%s > 0" % vi(l["is_"]),
                    "IBLEZ": "%s <= 0" % vi(l["is_"]), "IBGEZ": "%s >= 0" % vi(l["is_"])}[op]
            self.emit("      br = %s;" % cond)
            return ("cond", tgt)
        elif op == "NOP" or op.startswith("?"):
            raise NotImplementedError("lower %s at %04x" % (op, pc))
        else:
            raise NotImplementedError("lower %s at %04x" % (op, pc))
        return None

    def plan_loop(self, start, branch):
        """The block from start to the branch goes back to its own start. After one turn of it, the arrival of Q, the value of I and
        the last flags are known, and if every address of the turns that remain is inside the memory (a test before the
        first of them), the addresses are plain pointers. None if that cannot be told."""
        pcs = list(range(start, branch + 16, 8))
        if not FAST or start in self.hooks or any(p in self.labels for p in pcs[1:]):
            return None
        steps, other, total, uses, delta, at_branch = {}, {}, {}, {}, {}, {}
        div = False
        for p in pcs:
            _, _, u, l = self.pair(p)
            if u["E"] or not l:
                if u["E"]:
                    return None
                continue
            op = l["op"]
            if op in ("XGKICK", "XTOP", "XITOP", "WAITP", "MFP") or op in LAT_P or op in SYNC_P or op in BRANCHES and p != branch:
                return None
            div |= op in LAT_Q
            if p == branch:
                at_branch = dict(delta)
            step = {"LQI": 1, "SQI": 1, "LQD": -1, "SQD": -1}.get(op)
            reg = l["is_"] if op in ("LQ", "LQI", "LQD", "ILW", "ILWR", "ISW", "ISWR") else l["it"] if op in ("SQ", "SQI", "SQD") else None
            off = l["imm11"] if op in ("LQ", "SQ", "ILW", "ISW") else -1 if op in ("LQD", "SQD") else 0
            if reg:
                uses.setdefault(reg, []).append((delta.get(reg, 0) + off, op[0] == "S" or op[:2] == "IS", off))
            w = None
            if step:
                w = reg
            elif op in ("IADDIU", "IADDI", "ISUBIU"):
                w = l["it"]
                if l["is_"] == w:
                    step = l["imm15"] if op == "IADDIU" else -l["imm15"] if op == "ISUBIU" else l["imm5"]
            elif op in ("ILW", "ILWR"):
                w = l["it"]
            elif op in ("IADD", "ISUB", "IAND", "IOR"):
                w = l["id_"]
            elif op in ("FMAND", "FMOR", "FMEQ", "FSAND", "FSOR", "FSEQ", "FCGET", "MTIR"):
                w = l["it"]
            elif op in ("FCAND", "FCOR", "FCEQ"):
                w = 1
            if w:
                if step:
                    steps[p] = step
                    delta[w] = delta.get(w, 0) + step
                    total.setdefault(w, 0)
                else:
                    other[w] = op
        for r in delta:
            total[r] = delta[r]
        # how many turns are left
        l = self.pair(branch)[3]
        a, b = l["it"], l["is_"]
        if l["op"] == "IBNE":
            if a in other or b in other or bool(total.get(a)) == bool(total.get(b)):
                return None
            if not total.get(a):
                a, b = b, a
            s = total[a]
            left = "vi%d - %s - (%d)" % (a, vi(b), -at_branch.get(a, 0))  # zero at the last branch
            tests = ["(%s) %% %d == 0" % (left, abs(s))] if abs(s) > 1 else []
            turns = "(%s) / %d" % (left, -s)
        elif l["op"] == "IBGTZ" and total.get(b) == -1 and b not in other:
            turns = "vi%d - (%d)" % (b, -at_branch.get(b, 0))
            tests = []
        else:
            return None
        pointers = {}
        for r, us in uses.items():
            if r in other:
                # a pointer read from memory, for reading: the offsets are small
                if other[r] in ("ILW", "ILWR") and r not in total and all(not st and 0 <= off < 16 for _, st, off in us):
                    pointers[r] = "loaded"
                continue
            s = total.get(r, 0)
            lo, hi = min(x for x, _, _ in us), max(x for x, _, _ in us)
            pointers[r] = "step"
            tests.append("vi%d + (%d)%s >= 0" % (r, lo, " + turns * (%d)" % s if s < 0 else ""))
            tests.append("vi%d + (%d)%s <= 0x3FF" % (r, hi, " + turns * (%d)" % s if s > 0 else ""))
            if s:  # the value after the last turn
                tests.append("vi%d + (turns + 1) * (%d) >= 0" % (r, s))
        return dict(start=start, pcs=pcs, branch=branch, turns=turns, tests=["turns >= 0", "turns < 1024"] + tests, pointers=pointers, steps=steps, q=None, div=div,
                    mac={}, mac_last=0, reads_mac=False, n=self.loop_n)

    def fast_loop(self, plan):
        """the code of plan_loop's second version"""
        e = self.emit
        keep = self.out, self.n
        def turn(q, i, mac_last):
            self.out, self.n = [], plan["n"]
            self.reset_pipe()
            self.kick = None
            self.I_val = i
            self.fast = dict(plan, q=q, mac={}, mac_last=mac_last, reads_mac=False)
            for k, pc in enumerate(plan["pcs"]):
                self.gen_pair(pc, pc == plan["branch"] + 8)
            return self.out
        turn(None, None, 0)  # what one turn leaves
        f = self.fast
        q = f["q"] - (self.cycle + 1) if plan["div"] else None
        last = self.mac_inst[-1][1] if self.mac_inst else None
        body = turn(q, self.I_val, f["mac"][last] if last else 0xFF)
        f, self.fast = self.fast, None
        self.out, self.n = keep
        e("F_%04x:;" % plan["start"])
        e("  {")
        for r in sorted(plan["pointers"]):
            e("    uint32_t* m%d = mem + ((vi%d & 0x3FF) << 2);" % (r, r))
        if last or f["reads_mac"]:
            e("    float32x4_t v_mac = vu_unmac(mac)%s;" % "".join(", v_%s = VF0" % v for v in f["mac"]))
        e("    for(;;)")
        e("    {")
        self.out += body
        e("    if(!br) break;")
        if last:
            e("    v_mac = v_%s;" % last)
        if self.clip_inst:
            e("    clip = %s;" % self.clip_inst[-1][1])
        if not plan["div"]:
            e("    q_arr -= %d;" % (self.cycle + 1))
        e("    p_arr -= %d;" % (self.cycle + 1))
        e("    }")
        # as the first version leaves them
        for v, m in f["mac"].items():
            e("    %s = vu_mac(v_%s, 0x%02x);" % (v, v, m))
        if len(self.mac_inst):
            e("    mac = vu_mac(v_mac, 0x%02x);" % f["mac"][last])
        if plan["div"]:
            e("    q_arr = %d;" % f["q"])
        e("  }")
        e("  goto X_%04x;" % plan["start"])

    def run(self, name="vu_prog"):
        self.explore()
        if EXIT:
            self.liveness()
        e = self.emit
        e("/* generated by vu2c.py: entries %s, %d pairs */" % (
            ", ".join("%04x" % x for x in self.entries), len(self.seen)))
        e('#include "vu_rt.h"')
        if self.dyn_targets:
            # a JR to an address outside the switch ends the run
            e("#ifndef VU2C_JR_MISS")
            e("#define VU2C_JR_MISS(x) ((void)(x))")
            e("#endif")
        e('#ifndef VU_CLAMPF_DEFINED')
        e('/* Play!: +/-inf and NaN -> +/-FLT_MAX (signed then unsigned integer min) */')
        e('static inline float32x4_t vu_clampf(float32x4_t v)')
        e('{')
        e('  int32x4_t i = vminq_s32(vreinterpretq_s32_f32(v), vdupq_n_s32(0x7F7FFFFF));')
        e('  return vreinterpretq_f32_u32(vminq_u32(vreinterpretq_u32_s32(i), vdupq_n_u32(0xFF7FFFFFu)));')
        e('}')
        e('#endif')
        e('#ifndef VU_DIV_DEFINED')
        e('/* VU DIV: a zero divisor (exponent 0) gives +/-FLT_MAX, sign = xor of the signs */')
        e('static inline float vu_div(float a, float b)')
        e('{')
        e('  union { float f; uint32_t u; } x = {a}, y = {b}, r;')
        e('  if((y.u & 0x7F800000u) == 0) { r.u = 0x7F7FFFFFu | ((x.u ^ y.u) & 0x80000000u); return r.f; }')
        e('  return a / b;')
        e('}')
        e('#endif')
        e("")
        for h in sorted(self.hooks):
            # hand-written code can take over at this label (see hand0000a.c)
            e("#ifndef VU_HOOK_0x%04x" % h)
            e("#define VU_HOOK_0x%04x" % h)
            e("#endif")
        e("void %s(vu_state* s, uint32_t* mem, uint32_t entry)" % name)
        e("{")
        e("  const float32x4_t VF0 = {0.0f, 0.0f, 0.0f, 1.0f};")
        for r in range(1, 32):
            if EXIT and not self.lanes(self.at_entry, "vf%d" % r):
                e("  float32x4_t vf%d = VF0;" % r)
                continue
            e("  float32x4_t vf%d = s->vf[%d];" % (r, r))
        for r in range(1, 16):
            e("  int32_t vi%d = s->vi[%d];" % (r, r))
        e("  float32x4_t acc = s->acc;")
        e("  float q = s->q, p = s->p, I = s->i, q_hold = q, p_hold = p;")
        e("  int q_arr = 0, p_arr = 0;")
        e("  (void)q_hold; (void)p_hold; (void)q_arr; (void)p_arr;")
        e("  uint32_t mac = s->mac, clip = s->clip, jr = 0;")
        e("  int br = 0;")
        e("  (void)br; (void)jr; (void)mac; (void)p;")
        decl_at = len(self.out)
        e("  switch(entry)")
        e("  {")
        for x in self.entries:
            e("  case 0x%04x: goto L_%04x;" % (x, x))
        e("  default: goto L_exit;")
        e("  }")
        order = sorted(self.seen)
        prev = None
        self.reset_pipe()
        self.kick = None
        k = 0
        block, loops = None, []
        while k < len(order):
            pc = order[k]
            if pc in self.labels or prev is None or pc != prev + 8:
                if prev is not None:
                    self.flush_kick()
                    self.commit()
                e("L_%04x:;" % pc)
                block, self.loop_n = pc, self.n
                if pc in self.hooks:
                    e("    VU_HOOK_0x%04x" % pc)
                self.reset_pipe()
            u, l, br = self.gen_pair(pc)
            prev = pc
            k += 1
            end = bool(u["E"])
            if br or end:
                # delay slot
                ds = pc + 8
                u2, l2, br2 = self.gen_pair(ds, True)
                if br2:
                    raise NotImplementedError("branch in delay slot at %04x" % ds)
                self.flush_kick()
                prev = ds
                if k < len(order) and order[k] == ds:
                    k += 1
                if end:
                    self.commit()
                    e("    s->pad[0] = 0x%04x; goto L_exit;" % (pc + 16))
                elif br[0] == "goto":
                    self.commit()
                    e("    goto L_%04x;" % br[1])
                elif br[0] == "jr":
                    self.commit()
                    e("    switch(jr) {")
                    for x in sorted(self.dyn_targets):
                        e("    case 0x%04x: goto L_%04x;" % (x, x))
                    e("    default: VU2C_JR_MISS(jr); goto L_exit; }")
                else:
                    loop = self.plan_loop(block, pc) if br[1] == block else None
                    e("    if(br) {")
                    self.commit()
                    if loop:
                        e("      { int turns = %s; if(%s) goto F_%04x; }" % (loop["turns"], " && ".join(loop["tests"]), block))
                    e("      goto L_%04x;" % br[1])
                    e("    }")
                    if loop:
                        e("X_%04x:;" % block)
                        loops.append(loop)
                    # fall-through continues at pc + 16 with the same pipeline
                    nxt = pc + 16
                    if not (k < len(order) and order[k] == nxt):
                        self.commit()
                        e("    goto L_%04x;" % nxt)
                    else:
                        # the next pair is a label (fall-through); keep timing
                        pass
                if br is None or br[0] != "cond":
                    prev = None  # next emitted pair starts a fresh block
        if loops:
            e("    goto L_exit;")
            for loop in loops:
                self.fast_loop(loop)
        e("L_exit:")
        for r in range(1, 32):
            if EXIT and (r not in self.written or not self.lanes(self.at_exit, "vf%d" % r)):
                continue
            if EXIT:
                m, left = self.lanes(self.ever, "vf%d" % r), self.lanes(self.at_exit, "vf%d" % r)
                if left & ~m:
                    e("  s->vf[%d] = VU_SEL(%d, vf%d, s->vf[%d]);" % (r, m, r, r))
                    continue
            e("  s->vf[%d] = vf%d;" % (r, r))
        for r in range(1, 16):
            e("  s->vi[%d] = vi%d;" % (r, r))
        if EXIT:
            left = set(self.names(self.at_exit))
            m = self.lanes(self.ever, "acc")
            if m and self.lanes(self.at_exit, "acc"):
                e("  s->acc = %s;" % ("acc" if m == 15 or not self.lanes(self.at_exit, "acc") & ~m else "VU_SEL(%d, acc, s->acc)" % m))
            e("  " + " ".join(x for x, n in (("s->q = q_hold;", "Q"), ("s->p = p_hold;", "P"), ("s->i = I;", "I"), ("s->mac = mac;", "MAC"), ("s->clip = clip;", "CLIP")) if left & set(n.split())))
        else:
            e("  s->acc = acc; s->q = q_hold; s->p = p_hold; s->i = I; s->mac = mac; s->clip = clip;")
        e("}")
        self.out[decl_at:decl_at] = self.decls
        return "\n".join(self.out) + "\n"


def main():
    code = open(sys.argv[1], "rb").read()
    out = sys.argv[2]
    hooks = set()
    args = []
    for a in sys.argv[3:]:
        if a.startswith("--hooks="):  # --hooks=1b58,1c08: VU_HOOK_0x<pc> at those labels
            hooks |= {int(x, 16) for x in a[8:].split(",")}
        else:
            args.append(a)
    entries = [int(x, 16) for x in args]
    g = Gen(code, entries)
    g.hooks = hooks
    src = g.run()
    for h in hooks:
        assert h in g.labels, "hook %04x is not a label" % h
    open(out, "w").write(src)
    print("%s: %d pairs, %d labels" % (out, len(g.seen), len(g.labels)))


if __name__ == "__main__":
    main()
