"""The blocks of the IOP, translated ahead of time: python3 -I iop2c.py <out.cpp> <file.blk>...

The JIT makes 72 bytes of ARM code of each instruction: the few KB of the sound driver fill the caches several times
per image. Here a block is a C++ function, that gives the address of the next one:
    uint32 b_XXXXXXXX(CMIPS* c, uint32 pc)
The rest (cycles, exception for the end of the quota, nPC) is the same for all of them: CBasicBlock::Execute.
Used when the memory has the same instructions, word for word: IopBlockFind. Any other block goes to the JIT.

.blk files: recorded by the Mac's Play! with SM2_IOP_BLOCKS=file (begin, count, instructions).
Meaning of the instructions: MA_MIPSIV.cpp with MIPS_REGSIZE_32, the upper halves of the registers are left
alone (but by xori, mfhi and mflo, that copy them).
Memory: directly when the base register and its offsets are inside the 2 MB of RAM, else as the JIT does it for what has
no page (hardware registers, scratchpad, mirrors)."""
import struct
import sys

LOADS = {32: ("int8", "Byte"), 33: ("int16", "Half"), 35: ("uint32", "Word"), 36: ("uint8", "Byte"), 37: ("uint16", "Half")}
STORES = {40: ("uint8", "Byte"), 41: ("uint16", "Half"), 43: ("uint32", "Word")}
UNALIGNED = {34: "LWL", 38: "LWR", 42: "SWL", 46: "SWR"}


def read(paths):
    blocks = {}
    for p in paths:
        d = open(p, "rb").read()
        o = 0
        while o + 8 <= len(d):
            begin, n = struct.unpack_from("<2I", d, o)
            blocks[begin, struct.unpack_from("<%dI" % n, d, o + 8)] = 1
            o += 8 + 4 * n
    return sorted(blocks)


class Unknown(Exception):
    pass


def translate(begin, words, name):
    n = len(words)
    out, dirty, loaded = [], set(), set()   # registers held in locals: to be stored at the end; already there
    version = [0] * 32                      # changes with each write: a host pointer goes with one value of its base
    hosts = {}                              # (register, version) -> smallest and largest offset
    used = set()

    def fields(w):
        return w >> 26, w >> 21 & 31, w >> 16 & 31, w >> 11 & 31, w >> 6 & 31, w & 63, w & 0xFFFF, (w & 0xFFFF) - ((w & 0x8000) << 1)

    # first pass: the offsets used with each value of a base register
    for pas in (0, 1):
        version[:] = [0] * 32
        out.clear(); dirty.clear(); loaded.clear()
        made = set()
        end = None

        def r(i):
            if i == 0:
                return "0u"
            if i not in loaded:
                loaded.add(i)
                out.append("r%d = G(%d);" % (i, i))
            used.add(i)
            return "r%d" % i

        def put(i, text):
            out.append("r%d = %s;" % (i, text))
            loaded.add(i); dirty.add(i); used.add(i)
            version[i] += 1

        def host(rs, off, size):
            key = rs, version[rs]
            lo, hi = hosts.get(key, (off, off + size - 1))
            if pas == 0:
                hosts[key] = min(lo, off), max(hi, off + size - 1)
            v = "h%d_%d" % key
            if key not in made:
                made.add(key)
                out.append("char* const %s = Host(ram, %s, %d, %d);" % (v, r(rs), lo, hi))
            return v

        for i, w in enumerate(words):
            op, rs, rt, rd, sa, fn, uimm, imm = fields(w)
            at = 4 * i
            if w == 0:
                continue
            if op == 0:
                if fn in (0, 2, 3):
                    if rd:
                        put(rd, {0: "%s << %d", 2: "%s >> %d", 3: "(uint32)((int32)%s >> %d)"}[fn] % (r(rt), sa))
                elif fn in (4, 6, 7):
                    if rd:
                        put(rd, {4: "%s << (%s & 31)", 6: "%s >> (%s & 31)", 7: "(uint32)((int32)%s >> (%s & 31))"}[fn] % (r(rt), r(rs)))
                elif fn in (32, 33, 34, 35, 36, 37, 38, 39, 42, 43):
                    if not rd:
                        if fn in (42, 43):
                            raise Unknown("slt to r0")
                        continue
                    a, b = r(rs), r(rt)
                    put(rd, {32: "%s + %s", 33: "%s + %s", 34: "%s - %s", 35: "%s - %s", 36: "%s & %s", 37: "%s | %s", 38: "%s ^ %s",
                             39: "~(%s | %s)", 42: "(int32)%s < (int32)%s", 43: "%s < %s"}[fn] % (a, b))
                elif fn in (8, 9):
                    end = r(rs)
                    out.append("next = %s;" % end)
                    if fn == 9 and rd:
                        put(rd, "pc + %d" % (at + 8))
                elif fn == 12:
                    if i != n - 1:
                        raise Unknown("syscall inside")
                    out.append("Syscall(c, pc + %d);" % at)
                elif fn in (16, 18):
                    if rd:
                        reg = "nHI" if fn == 16 else "nLO"
                        put(rd, "c->m_State.%s[0]" % reg)
                        out.append("c->m_State.nGPR[%d].nV[1] = c->m_State.%s[1];" % (rd, reg))
                elif fn in (17, 19):
                    raise Unknown("mthi, mtlo")
                elif fn in (24, 25):
                    if rd:
                        raise Unknown("mult with rd")
                    out.append(("{ int64 p = (int64)(int32)%s * (int32)%s;" if fn == 24 else "{ uint64 p = (uint64)%s * %s;") % (r(rs), r(rt)) +
                               " c->m_State.nLO[0] = (uint32)p; c->m_State.nHI[0] = (uint32)((uint64)p >> 32); }")
                elif fn in (26, 27):
                    out.append("Div%s(c, %s, %s);" % ("S" if fn == 26 else "U", r(rs), r(rt)))
                else:
                    raise Unknown("special %d" % fn)
            elif op == 1:
                if rt > 1:
                    raise Unknown("regimm %d" % rt)
                out.append("next = (int32)%s %s 0 ? pc + %d : pc + %d;" % (r(rs), "<" if rt == 0 else ">=", (at + 4 + (imm << 2)) & 0xFFFFFFFF, 4 * n)); end = 1
            elif op in (2, 3):
                if op == 3:
                    put(31, "pc + %d" % (at + 8))
                out.append("next = ((pc + %d) & 0xF0000000) | 0x%08X;" % (at, (w & 0x03FFFFFF) << 2)); end = 1
            elif op in (4, 5, 6, 7):
                if op in (6, 7) and rt:
                    raise Unknown("blez with rt")
                c = "%s %s %s" % (r(rs), "==" if op == 4 else "!=", r(rt)) if op < 6 else "(int32)%s %s 0" % (r(rs), "<=" if op == 6 else ">")
                out.append("next = %s ? pc + %du : pc + %du;" % (c, (at + 4 + (imm << 2)) & 0xFFFFFFFF, 4 * n)); end = 1
            elif op in (8, 9):
                if op == 9 and rt == 0 and rs == 0:   # call of another module: see CMA_MIPSIV::ADDIU
                    if i != n - 1:
                        raise Unknown("call inside")
                    out.append("Syscall(c, pc + %d);" % at)
                elif rt == 0:
                    if op == 8:
                        raise Unknown("addi to r0")
                else:
                    put(rt, "%s + %du" % (r(rs), imm & 0xFFFFFFFF) if rs else "%du" % (imm & 0xFFFFFFFF))
            elif op in (10, 11):
                if not rt:
                    raise Unknown("slti to r0")
                put(rt, "(int32)%s < %d" % (r(rs), imm) if op == 10 else "%s < %du" % (r(rs), imm & 0xFFFFFFFF))
            elif op in (12, 13, 14, 15):
                if op == 14 and not rt:
                    raise Unknown("xori to r0")
                if rt:
                    put(rt, "0x%08Xu" % (uimm << 16) if op == 15 else "%s %s %du" % (r(rs), {12: "&", 13: "|", 14: "^"}[op], uimm))
                    if op == 14 and rs != rt:   # CMA_MIPSIV::XORI copies the upper half, whatever the size of the registers
                        out.append("c->m_State.nGPR[%d].nV[1] = c->m_State.nGPR[%d].nV[1];" % (rt, rs))
            elif op == 16:
                if w == 0x40086000 | (w & 0x001F0000) and rt:   # mfc0 rt, status
                    put(rt, "c->m_State.nCOP0[CCOP_SCU::STATUS]")
                elif w == 0x40806000 | (w & 0x001F0000):         # mtc0 rt, status
                    out.append("c->m_State.nCOP0[CCOP_SCU::STATUS] = %s | (c->m_State.nCOP0[CCOP_SCU::STATUS] & CMIPS::STATUS_EXL);" % r(rt))
                else:
                    raise Unknown("cop0 %08X" % w)
            elif op in LOADS:
                t, kind = LOADS[op]
                if rt:
                    size = {"Byte": 1, "Half": 2, "Word": 4}[kind]
                    h = host(rs, imm, size)
                    cast = "(uint32)(int32)(%s)" % t
                    put(rt, "__builtin_expect(%s != nullptr, 1) ? %sLD(%s, %s, %d) : %sGet%s(c, %s + %du)" % (h, "(uint32)(int32)" if t[0] == "i" else "", t, h, imm, cast, kind, r(rs), imm & 0xFFFFFFFF))
            elif op in STORES:
                t, kind = STORES[op]
                h = host(rs, imm, {"Byte": 1, "Half": 2, "Word": 4}[kind])
                v = r(rt)
                out.append("if(__builtin_expect(%s != nullptr, 1)) LD(%s, %s, %d) = (%s)%s; else Set%s(c, %s, %s + %du);" % (h, t, h, imm, t, v, kind, v, r(rs), imm & 0xFFFFFFFF))
            elif op in UNALIGNED:
                call = "%s_Proxy(%s + %du, %s, c)" % (UNALIGNED[op], r(rs), imm & 0xFFFFFFFF, r(rt))
                if op in (34, 38):
                    if rt:
                        put(rt, call)
                else:
                    out.append(call + ";")
            else:
                raise Unknown("op %d" % op)
            if end is not None and op != 0 and i not in (n - 2, n - 1) and op in (1, 2, 3, 4, 5, 6, 7):
                raise Unknown("branch inside")
            if op == 0 and fn in (8, 9) and i != n - 2:
                raise Unknown("jump inside")
    text = "static uint32 %s(CMIPS* c, uint32 pc)\n{\n" % name
    if used:
        text += "\tuint32 %s;\n" % ", ".join("r%d" % x for x in sorted(used))
    if end is not None:
        text += "\tuint32 next;\n"
    if any("ram" in x for x in out):
        text += "\tchar* const ram = Ram(c);\n"
    text += "".join("\t%s\n" % x for x in out)
    text += "".join("\tG(%d) = r%d;\n" % (x, x) for x in sorted(dirty))
    return text + "\treturn %s;\n}\n" % ("next" if end is not None else "pc + %d" % (4 * n))


def main():
    out, blocks = sys.argv[1], read(sys.argv[2:])
    code, table, data, refused, seen = [], [], [], {}, {}
    for begin, words in blocks:
        k = seen[begin] = seen.get(begin, 0) + 1
        name = "b_%08X" % begin + ("_%d" % k if k > 1 else "")
        try:
            code.append(translate(begin, words, name))
        except Unknown as e:
            refused[str(e)] = refused.get(str(e), 0) + 1
            continue
        table.append("\t{0x%08X, %d, %d, %s},\n" % (begin, len(words), len(data), name))
        data += words
    open(out, "w").write("// Made by iop2c.py: do not edit\n#include \"iop_blocks.h\"\n\n" + "\n".join(code) + "\nstatic const uint32 WORDS[] = {\n" +
                         "".join("\t" + ", ".join("0x%08X" % x for x in data[i:i + 12]) + ",\n" for i in range(0, len(data), 12)) + "};\n" +
                         "static const IOP_BLOCK BLOCKS[] = {\n" + "".join(table) + "};\n\n#include \"iop_find.h\"\n")
    print("%d blocks, %d instructions; left to the JIT: %s" % (len(table), len(data), refused or "none"))


main()
