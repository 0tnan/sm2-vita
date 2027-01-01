"""Static census of the EE code in a PS2 ELF (.text), decoded by opcode field.

Classifies every instruction word into the groups that matter for an ARMv7
port: plain 32-bit integer, 64-bit integer (d*), 128-bit (lq/sq, MMI SIMD),
FPU (COP1), VU0 macro mode (COP2, lqc2/sqc2), control flow and system.
Also counts jal targets (a lower bound on the number of functions).
Usage: python3 -I ee_stats.py <elf>
"""
import struct, sys
from collections import Counter

SPECIAL64 = {0x14: "dsllv", 0x16: "dsrlv", 0x17: "dsrav", 0x2C: "dadd", 0x2D: "daddu",
             0x2E: "dsub", 0x2F: "dsubu", 0x38: "dsll", 0x3A: "dsrl", 0x3B: "dsra",
             0x3C: "dsll32", 0x3E: "dsrl32", 0x3F: "dsra32"}
MMI_SCALAR = {0x00: "madd", 0x01: "maddu", 0x04: "plzcw", 0x10: "mfhi1", 0x11: "mthi1",
              0x12: "mflo1", 0x13: "mtlo1", 0x18: "mult1", 0x19: "multu1", 0x1A: "div1",
              0x1B: "divu1", 0x20: "madd1", 0x21: "maddu1"}
MMI3 = {0x12: "por", 0x13: "pnor", 0x0E: "pcpyud", 0x1B: "pcpyh", 0x0D: "pexcw"}
MMI2 = {0x0E: "pcpyld", 0x12: "pand", 0x13: "pxor"}


def sections(d):
    shoff, = struct.unpack_from("<I", d, 32)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", d, 46)
    secs = [struct.unpack_from("<10I", d, shoff + i * shentsize) for i in range(shnum)]
    stro = secs[shstrndx][4]
    out = {}
    for s in secs:
        out[d[stro + s[0]:d.index(b"\0", stro + s[0])].decode()] = s
    return out


def classify(w):
    op = w >> 26
    fn = w & 0x3F
    if w == 0:
        return "nop", None
    if op == 0x00:
        if fn in SPECIAL64:
            return "int64", SPECIAL64[fn]
        if fn in (0x08, 0x09):
            return "branch", "jr" if fn == 8 else "jalr"
        if fn in (0x0C, 0x0D, 0x0F):
            return "system", {0x0C: "syscall", 0x0D: "break", 0x0F: "sync"}[fn]
        if fn in (0x18, 0x19, 0x1A, 0x1B):
            return "muldiv", None
        if fn in (0x0A, 0x0B):
            return "int32", "movz/movn"
        if fn in (0x28, 0x29):
            return "mmi-scalar", "mfsa/mtsa"
        return "int32", None
    if op == 0x01:
        rt = (w >> 16) & 0x1F
        if rt in (0x18, 0x19):
            return "mmi-scalar", "mtsab/mtsah"
        return "branch", None
    if op in (0x02, 0x03):
        return "branch", "j" if op == 2 else "jal"
    if op in (0x04, 0x05, 0x06, 0x07, 0x14, 0x15, 0x16, 0x17):
        return "branch", None
    if 0x08 <= op <= 0x0F:
        return "int32", None
    if op in (0x18, 0x19):
        return "int64", "daddi(u)"
    if op == 0x10:
        return "system", "cop0"
    if op == 0x11:
        return "fpu", None
    if op == 0x12:
        if (w >> 25) & 1:
            return "vu0-macro", "vu0 op"
        rs = (w >> 21) & 0x1F
        return "vu0-macro", {1: "qmfc2", 5: "qmtc2", 2: "cfc2", 6: "ctc2", 8: "bc2"}.get(rs, "cop2 move")
    if op == 0x1C:
        if fn in MMI_SCALAR:
            return "mmi-scalar", MMI_SCALAR[fn]
        sub = (w >> 6) & 0x1F
        if fn == 0x29 and sub in MMI3:
            return "mmi-simd", MMI3[sub]
        if fn == 0x09 and sub in MMI2:
            return "mmi-simd", MMI2[sub]
        return "mmi-simd", "mmi%02X.%02X" % (fn, sub)
    if op in (0x1A, 0x1B, 0x37, 0x3F, 0x2C, 0x2D, 0x27):
        return "mem64", {0x1A: "ldl", 0x1B: "ldr", 0x37: "ld", 0x3F: "sd", 0x2C: "sdl", 0x2D: "sdr", 0x27: "lwu"}[op]
    if op in (0x1E, 0x1F):
        return "mem128", "lq" if op == 0x1E else "sq"
    if op in (0x36, 0x3E):
        return "vu0-macro", "lqc2" if op == 0x36 else "sqc2"
    if op in (0x31, 0x39):
        return "fpu", "lwc1/swc1"
    if 0x20 <= op <= 0x2E:
        return "mem32", None
    if op in (0x2F, 0x33):
        return "system", "cache/pref"
    return "unknown", "op%02X" % op


def main():
    d = open(sys.argv[1], "rb").read()
    secs = sections(d)
    t = secs[".text"]
    addr, off, size = t[3], t[4], t[5]
    words = struct.unpack_from("<%dI" % (size // 4), d, off)
    groups, detail = Counter(), Counter()
    jal_targets = set()
    for i, w in enumerate(words):
        g, n = classify(w)
        groups[g] += 1
        if n:
            detail[(g, n)] += 1
        if w >> 26 == 3:
            jal_targets.add(((addr + 4 * i) & 0xF0000000) | ((w & 0x3FFFFFF) << 2))
    total = len(words)
    print(".text 0x%08X, %d words (%.2f M)" % (addr, total, total / 1e6))
    for g, c in groups.most_common():
        print("  %-11s %8d  %5.1f %%" % (g, c, 100.0 * c / total))
    print("details:")
    for (g, n), c in sorted(detail.items(), key=lambda kv: -kv[1])[:40]:
        print("  %-11s %-14s %8d" % (g, n, c))
    inside = [x for x in jal_targets if addr <= x < addr + size]
    print("distinct jal targets in .text: %d (of %d)" % (len(inside), len(jal_targets)))


if __name__ == "__main__":
    main()
