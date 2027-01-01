"""Statistics on an Xbox game's executable, read straight from its XISO.

Reads the XDVDFS file system to find default.xbe, parses the XBE header
(sections, XDK library versions), then linearly disassembles the executable
sections with capstone and counts instruction classes that matter for a
static recompilation to a 32-bit ARM host.

Prints statistics only; never writes game data anywhere.
Usage: python -I analyze_xbe.py <image.iso> [--dump-xbe <path>]
"""
import collections
import struct
import sys

from capstone import Cs, CS_ARCH_X86, CS_MODE_32, CS_OP_MEM
from capstone import x86_const as X

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"


def find_volume(f):
    # Trimmed XISO: game partition starts at 0. Redump ISO: at 0x18300000
    # (some titles 0xFD90000 or 0x2080000).
    for base in (0, 0x18300000, 0xFD90000, 0x2080000):
        f.seek(base + 32 * SECTOR)
        if f.read(20) == MAGIC:
            return base
    raise SystemExit("no XDVDFS volume descriptor found")


def read_dir(f, base, sector, size):
    f.seek(base + sector * SECTOR)
    data = f.read(size)
    entries = {}

    def walk(off):
        if off * 4 + 14 > len(data):
            return
        left, right, start, fsize, attr, nlen = struct.unpack_from("<HHIIBB", data, off * 4)
        if left == 0xFFFF and right == 0xFFFF and start == 0xFFFFFFFF:
            return
        name = data[off * 4 + 14: off * 4 + 14 + nlen].decode("latin-1")
        entries[name.lower()] = (start, fsize, attr)
        if left not in (0, 0xFFFF):
            walk(left)
        if right not in (0, 0xFFFF):
            walk(right)

    walk(0)
    return entries


def main():
    path = sys.argv[1]
    f = open(path, "rb")
    base = find_volume(f)
    f.seek(base + 32 * SECTOR + 20)
    root_sector, root_size = struct.unpack("<II", f.read(8))
    root = read_dir(f, base, root_sector, root_size)
    print(f"volume at {base:#x}; root entries: {len(root)}")
    start, size, _ = root["default.xbe"]
    f.seek(base + start * SECTOR)
    xbe = f.read(size)
    print(f"default.xbe: {size / 1e6:.2f} MB")
    if "--dump-xbe" in sys.argv:
        open(sys.argv[sys.argv.index("--dump-xbe") + 1], "wb").write(xbe)

    assert xbe[:4] == b"XBEH"
    xbase, = struct.unpack_from("<I", xbe, 0x104)
    img_size, = struct.unpack_from("<I", xbe, 0x10C)
    nsec, sec_addr = struct.unpack_from("<II", xbe, 0x11C)
    nlib, lib_addr = struct.unpack_from("<II", xbe, 0x160)
    ep_enc, = struct.unpack_from("<I", xbe, 0x128)
    off = lambda va: va - xbase  # header-relative VA -> file offset

    print(f"base {xbase:#x}, image size {img_size / 1e6:.2f} MB, "
          f"entry {ep_enc ^ 0xA8FC57AB:#x} (retail key)")

    libs = []
    for i in range(nlib):
        name, maj, mnr, bld, flg = struct.unpack_from("<8sHHHH", xbe, off(lib_addr) + i * 16)
        libs.append(f"{name.rstrip(b"\0").decode("latin-1")} {maj}.{mnr}.{bld}")
    print("XDK libraries:", ", ".join(libs))

    sections = []
    for i in range(nsec):
        flags, va, vsz, raw, rsz, name_va = struct.unpack_from("<IIIIII", xbe, off(sec_addr) + i * 0x38)
        n = xbe[off(name_va): off(name_va) + 16].split(b"\0")[0].decode("latin-1")
        sections.append((n, flags, va, vsz, raw, rsz))
    print(f"\n{'section':10} {'VA':>10} {'size':>10}  exec")
    for n, flags, va, vsz, raw, rsz in sections:
        print(f"{n:10} {va:#10x} {vsz:10d}  {'x' if flags & 4 else ''}")

    md = Cs(CS_ARCH_X86, CS_MODE_32)
    md.detail = True
    total = collections.Counter()
    per_sec = {}
    mnem = collections.Counter()
    for n, flags, va, vsz, raw, rsz in sections:
        if not flags & 4:
            continue
        code = xbe[raw: raw + rsz]
        c = collections.Counter()
        pos = 0
        while pos < len(code):
            got = False
            for ins in md.disasm(code[pos:], va + pos):
                got = True
                pos = ins.address - va + ins.size
                c["insn"] += 1
                c["bytes"] += ins.size
                g = ins.groups
                m = ins.mnemonic
                mnem[m] += 1
                if X.X86_GRP_FPU in g or m.startswith("f"):
                    c["x87"] += 1
                if any(op.type == X.X86_OP_REG and X.X86_REG_XMM0 <= op.reg <= X.X86_REG_XMM7
                       for op in ins.operands):
                    c["sse"] += 1
                if any(op.type == X.X86_OP_REG and X.X86_REG_MM0 <= op.reg <= X.X86_REG_MM7
                       for op in ins.operands):
                    c["mmx"] += 1
                if any(op.type == CS_OP_MEM for op in ins.operands):
                    c["mem"] += 1
                if m == "call":
                    c["call"] += 1
                    if ins.operands and ins.operands[0].type != X.X86_OP_IMM:
                        c["icall"] += 1
                if m in ("fnstsw", "sahf"):
                    c["fpflags"] += 1
                if m.startswith("rep") or m.startswith("lock"):
                    c["prefixed"] += 1
                if ins.prefix[0] == 0xF0:
                    c["lock"] += 1
                if X.X86_GRP_JUMP in g and m != "jmp":
                    c["jcc"] += 1
                if m == "ret":
                    c["ret"] += 1
            if not got:            # undecodable byte (data in code): skip it
                pos += 1
                c["skipped"] += 1
        per_sec[n] = c
        total.update(c)

    def show(name, c):
        i = c["insn"] or 1
        print(f"{name:10} {c['insn']:9d} insn {c['bytes'] / 1e6:6.2f} MB | "
              f"x87 {100 * c['x87'] / i:4.1f}%  sse {100 * c['sse'] / i:4.1f}%  "
              f"mem-operand {100 * c['mem'] / i:4.1f}%  jcc {100 * c['jcc'] / i:4.1f}%  "
              f"call {100 * c['call'] / i:4.1f}% (indirect {c['icall']})  "
              f"fnstsw/sahf {c['fpflags']}  lock {c['lock']}  ret {c['ret']}")

    print("\nlinear-sweep disassembly of executable sections:")
    for n, c in per_sec.items():
        show(n, c)
    show("TOTAL", total)
    print("\ntop mnemonics:", ", ".join(f"{m} {100 * k / total['insn']:.1f}%"
                                         for m, k in mnem.most_common(25)))


if __name__ == "__main__":
    main()
