"""VU (PS2 vector unit) microcode decoder.

decode_upper(w) / decode_lower(w) -> dict(op=..., fields...)
Pairs are 64 bits: lower word at +0, upper word at +4. If the upper's I bit
(31) is set, the lower word is a float immediate loaded into I.
Usage: python3 -I vudis.py <micro.bin> <entry_hex> [count]
"""
import struct, sys

BC = "xyzw"

def dest(w):
    return "".join(c for i, c in enumerate("xyzw") if (w >> (24 - i)) & 1)

UPPER_EXT = {}
for i, n in enumerate(["ADDA", "SUBA", "MADDA", "MSUBA"]):
    for b in range(4):
        UPPER_EXT[i * 4 + b] = (n + "bc", b)
UPPER_EXT.update({0x10: ("ITOF0",), 0x11: ("ITOF4",), 0x12: ("ITOF12",), 0x13: ("ITOF15",),
                  0x14: ("FTOI0",), 0x15: ("FTOI4",), 0x16: ("FTOI12",), 0x17: ("FTOI15",),
                  0x1C: ("MULAq",), 0x1D: ("ABS",), 0x1E: ("MULAi",), 0x1F: ("CLIP",),
                  0x20: ("ADDAq",), 0x21: ("MADDAq",), 0x22: ("ADDAi",), 0x23: ("MADDAi",),
                  0x24: ("SUBAq",), 0x25: ("MSUBAq",), 0x26: ("SUBAi",), 0x27: ("MSUBAi",),
                  0x28: ("ADDA",), 0x29: ("MADDA",), 0x2A: ("MULA",), 0x2C: ("SUBA",),
                  0x2D: ("MSUBA",), 0x2E: ("OPMULA",), 0x2F: ("NOP",)})
for b in range(4):
    UPPER_EXT[0x18 + b] = ("MULAbc", b)

UPPER = {}
for i, n in enumerate(["ADD", "SUB", "MADD", "MSUB", "MAX", "MINI", "MUL"]):
    for b in range(4):
        UPPER[i * 4 + b] = (n + "bc", b)
UPPER.update({0x1C: ("MULq",), 0x1D: ("MAXi",), 0x1E: ("MULi",), 0x1F: ("MINIi",),
              0x20: ("ADDq",), 0x21: ("MADDq",), 0x22: ("ADDi",), 0x23: ("MADDi",),
              0x24: ("SUBq",), 0x25: ("MSUBq",), 0x26: ("SUBi",), 0x27: ("MSUBi",),
              0x28: ("ADD",), 0x29: ("MADD",), 0x2A: ("MUL",), 0x2B: ("MAX",),
              0x2C: ("SUB",), 0x2D: ("MSUB",), 0x2E: ("OPMSUB",), 0x2F: ("MINI",)})

LOWER_EXT = {0x30: "MOVE", 0x31: "MR32", 0x34: "LQI", 0x35: "SQI", 0x36: "LQD", 0x37: "SQD",
             0x38: "DIV", 0x39: "SQRT", 0x3A: "RSQRT", 0x3B: "WAITQ", 0x3C: "MTIR", 0x3D: "MFIR",
             0x3E: "ILWR", 0x3F: "ISWR", 0x40: "RNEXT", 0x41: "RGET", 0x42: "RINIT", 0x43: "RXOR",
             0x64: "MFP", 0x68: "XTOP", 0x69: "XITOP", 0x6C: "XGKICK", 0x70: "ESADD", 0x71: "ERSADD",
             0x72: "ELENG", 0x73: "ERLENG", 0x74: "EATANxy", 0x75: "EATANxz", 0x76: "ESUM",
             0x78: "ESQRT", 0x79: "ERSQRT", 0x7A: "ERCPR", 0x7B: "WAITP", 0x7C: "ESIN",
             0x7D: "EATAN", 0x7E: "EEXP"}
LOWER_OP = {0x30: "IADD", 0x31: "ISUB", 0x32: "IADDI", 0x34: "IAND", 0x35: "IOR"}
LOWER = {0x00: "LQ", 0x01: "SQ", 0x04: "ILW", 0x05: "ISW", 0x08: "IADDIU", 0x09: "ISUBIU",
         0x10: "FCEQ", 0x11: "FCSET", 0x12: "FCAND", 0x13: "FCOR", 0x14: "FSEQ", 0x15: "FSSET",
         0x16: "FSAND", 0x17: "FSOR", 0x18: "FMEQ", 0x1A: "FMAND", 0x1B: "FMOR", 0x1C: "FCGET",
         0x20: "B", 0x21: "BAL", 0x24: "JR", 0x25: "JALR", 0x28: "IBEQ", 0x29: "IBNE",
         0x2C: "IBLTZ", 0x2D: "IBGTZ", 0x2E: "IBLEZ", 0x2F: "IBGEZ"}
BRANCHES = {"B", "BAL", "JR", "JALR", "IBEQ", "IBNE", "IBLTZ", "IBGTZ", "IBLEZ", "IBGEZ"}

def sext(v, bits):
    return v - (1 << bits) if v & (1 << (bits - 1)) else v

def decode_upper(w):
    d = dict(raw=w, I=(w >> 31) & 1, E=(w >> 30) & 1, M=(w >> 29) & 1, D=(w >> 28) & 1, T=(w >> 27) & 1,
             dest=dest(w), ft=(w >> 16) & 31, fs=(w >> 11) & 31, fd=(w >> 6) & 31)
    op = w & 0x3F
    if op >= 0x3C:
        e = (((w >> 6) & 31) << 2) | (w & 3)
        info = UPPER_EXT.get(e, ("?U%02x" % e,))
    else:
        info = UPPER.get(op, ("?u%02x" % op,))
    d["op"] = info[0]
    if len(info) > 1:
        d["bc"] = info[1]
    return d

def decode_lower(w):
    d = dict(raw=w, dest=dest(w), it=(w >> 16) & 31, is_=(w >> 11) & 31, id_=(w >> 6) & 31,
             ft=(w >> 16) & 31, fs=(w >> 11) & 31)
    if w >> 25 == 0x40:
        op = w & 0x3F
        if op >= 0x3C:
            e = (((w >> 6) & 31) << 2) | (w & 3)
            d["op"] = LOWER_EXT.get(e, "?L%02x" % e)
            d["fsf"] = (w >> 21) & 3
            d["ftf"] = (w >> 23) & 3
        else:
            d["op"] = LOWER_OP.get(op, "?l%02x" % op)
            d["imm5"] = sext((w >> 6) & 31, 5)
    else:
        op = w >> 25
        d["op"] = LOWER.get(op, "?o%02x" % op)
        d["imm11"] = sext(w & 0x7FF, 11)
        d["imm15"] = (((w >> 21) & 15) << 11) | (w & 0x7FF)
        d["imm12"] = (((w >> 21) & 1) << 11) | (w & 0x7FF)
        d["imm24"] = w & 0xFFFFFF
    return d

def fmt_upper(u):
    op = u["op"]
    if op == "NOP":
        s = "nop"
    else:
        name = op.replace("bc", BC[u.get("bc", 0)]).lower()
        dd = "." + u["dest"] if u["dest"] else ""
        if op in ("CLIP",):
            s = "clipw.xyz vf%02d, vf%02d" % (u["fs"], u["ft"])
        elif op.startswith(("ITOF", "FTOI", "ABS")):
            s = "%s%s vf%02d, vf%02d" % (name, dd, u["ft"], u["fs"])
        elif op.endswith("A") or "A" in op[:6] and op not in ("MADD", "MAX") and ("ADDA" in op or "SUBA" in op or "MULA" in op or "MADDA" in op or "MSUBA" in op or op == "OPMULA"):
            tail = "" if op.endswith(("q", "i")) else ", vf%02d" % u["ft"]
            s = "%s%s acc, vf%02d%s" % (name, dd, u["fs"], tail)
        else:
            tail = "" if op.endswith(("q", "i")) else ", vf%02d" % u["ft"]
            s = "%s%s vf%02d, vf%02d%s" % (name, dd, u["fd"], u["fs"], tail)
    flags = "".join(f for f in "IEMDT" if u[f])
    return s + (" [%s]" % flags if flags else "")

def fmt_lower(l, pc):
    op = l["op"]
    dd = "." + l["dest"] if l["dest"] else ""
    if op in ("LQ",):
        return "lq%s vf%02d, %d(vi%02d)" % (dd, l["ft"], l["imm11"], l["is_"])
    if op == "SQ":
        return "sq%s vf%02d, %d(vi%02d)" % (dd, l["fs"], l["imm11"], l["it"])
    if op in ("ILW", "ISW"):
        return "%s%s vi%02d, %d(vi%02d)" % (op.lower(), dd, l["it"], l["imm11"], l["is_"])
    if op in ("IADDIU", "ISUBIU"):
        return "%s vi%02d, vi%02d, 0x%x" % (op.lower(), l["it"], l["is_"], l["imm15"])
    if op in ("IADD", "ISUB", "IAND", "IOR"):
        return "%s vi%02d, vi%02d, vi%02d" % (op.lower(), l["id_"], l["is_"], l["it"])
    if op == "IADDI":
        return "iaddi vi%02d, vi%02d, %d" % (l["it"], l["is_"], l["imm5"])
    if op in BRANCHES:
        tgt = pc + 8 + l["imm11"] * 8
        if op == "B":
            return "b 0x%04x" % tgt
        if op == "BAL":
            return "bal vi%02d, 0x%04x" % (l["it"], tgt)
        if op == "JR":
            return "jr vi%02d" % l["is_"]
        if op == "JALR":
            return "jalr vi%02d, vi%02d" % (l["it"], l["is_"])
        if op in ("IBEQ", "IBNE"):
            return "%s vi%02d, vi%02d, 0x%04x" % (op.lower(), l["it"], l["is_"], tgt)
        return "%s vi%02d, 0x%04x" % (op.lower(), l["is_"], tgt)
    if op in ("LQI", "LQD"):
        return "%s%s vf%02d, (vi%02d%s)" % (op.lower(), dd, l["ft"], l["is_"], "++" if op == "LQI" else "--")
    if op in ("SQI", "SQD"):
        return "%s%s vf%02d, (vi%02d%s)" % (op.lower(), dd, l["fs"], l["it"], "++" if op == "SQI" else "--")
    if op in ("MOVE", "MR32"):
        return "%s%s vf%02d, vf%02d" % (op.lower(), dd, l["ft"], l["fs"])
    if op in ("DIV", "RSQRT"):
        return "%s q, vf%02d%s, vf%02d%s" % (op.lower(), l["fs"], "xyzw"[l["fsf"]], l["ft"], "xyzw"[l["ftf"]])
    if op == "SQRT":
        return "sqrt q, vf%02d%s" % (l["ft"], "xyzw"[l["ftf"]])
    if op in ("MTIR",):
        return "mtir vi%02d, vf%02d%s" % (l["it"], l["fs"], "xyzw"[l["fsf"]])
    if op in ("MFIR",):
        return "mfir%s vf%02d, vi%02d" % (dd, l["ft"], l["is_"])
    if op in ("ILWR", "ISWR"):
        return "%s%s vi%02d, (vi%02d)" % (op.lower(), dd, l["it"], l["is_"])
    if op in ("XGKICK",):
        return "xgkick vi%02d" % l["is_"]
    if op in ("XTOP", "XITOP"):
        return "%s vi%02d" % (op.lower(), l["it"])
    if op in ("FCAND", "FCOR", "FCEQ", "FCSET"):
        return "%s vi01, 0x%06x" % (op.lower(), l["imm24"])
    if op in ("FSAND", "FSOR", "FSEQ", "FSSET"):
        return "%s vi%02d, 0x%03x" % (op.lower(), l["it"], l["imm12"])
    if op in ("FMAND", "FMOR", "FMEQ"):
        return "%s vi%02d, vi%02d" % (op.lower(), l["it"], l["is_"])
    if op == "FCGET":
        return "fcget vi%02d" % l["it"]
    if op == "MFP":
        return "mfp%s vf%02d, p" % (dd, l["ft"])
    if op.startswith("E") or op in ("WAITQ", "WAITP", "MFP"):
        return "%s vf%02d%s" % (op.lower(), l["fs"], "xyzw"[l["fsf"]]) if op.startswith("E") else op.lower()
    return op.lower() + " ?"

def pair(code, pc):
    lo, up = struct.unpack_from("<II", code, pc)
    return lo, up

def listing(code, start, count):
    out = []
    for k in range(count):
        pc = start + 8 * k
        if pc + 8 > len(code):
            break
        lo, up = pair(code, pc)
        u = decode_upper(up)
        if u["I"]:
            ls = "loi %g" % struct.unpack("<f", struct.pack("<I", lo))[0]
        else:
            ls = fmt_lower(decode_lower(lo), pc)
        out.append("%04x: %-44s %s" % (pc, fmt_upper(u), ls))
    return out

if __name__ == "__main__":
    code = open(sys.argv[1], "rb").read()
    start = int(sys.argv[2], 16)
    n = int(sys.argv[3]) if len(sys.argv) > 3 else 64
    print("\n".join(listing(code, start, n)))
