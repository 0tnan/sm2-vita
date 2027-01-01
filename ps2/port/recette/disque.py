"""What the port takes from the disc of the game (SLES-52372): files of the ISO, VU1 programs, modules of the IOP.
Only reads; used by applique.py and releve.py."""
import hashlib, struct

NEEDED = ["SLES_523.72", "IOPRP300.IMG", "LIBSD.IRX", "LIQUID_F.IRX", "MCMAN.IRX", "MCSERV.IRX", "PADMAN.IRX", "SDRDRV.IRX", "SIO2MAN.IRX"]
# where the modules are once loaded (Play!'s IOP gives the same places each time)
MODULES = [("LIBSD.IRX", 0x12700), ("SDRDRV.IRX", 0x1C100), ("SIO2MAN.IRX", 0x1E600), ("LIQUID_F.IRX", 0x1FE00), ("SIO2MAN.IRX", 0x153400), ("PADMAN.IRX", 0x154C00)]


class WrongDisc(Exception):
    pass


def iso_files(path, names=NEEDED):
    """the files of the root of an ISO 9660 image, by name"""
    out = {}
    with open(path, "rb") as f:
        f.seek(16 * 2048)
        pvd = f.read(2048)
        if pvd[:6] != b"\x01CD001":
            raise WrongDisc("ce fichier n'est pas une image de disque (.iso)")
        where, size = struct.unpack_from("<I", pvd, 158)[0], struct.unpack_from("<I", pvd, 166)[0]
        f.seek(where * 2048)
        d = f.read(size)
        o = 0
        while o < len(d):
            n = d[o]
            if n == 0:  # the records do not cross the sectors
                o = (o // 2048 + 1) * 2048
                continue
            name = d[o + 33:o + 33 + d[o + 32]].decode("latin1").split(";")[0]
            if name in names:
                f.seek(struct.unpack_from("<I", d, o + 2)[0] * 2048)
                out[name] = f.read(struct.unpack_from("<I", d, o + 10)[0])
            o += n
    return out


def sha1(b):
    return hashlib.sha1(b).hexdigest()


def section(elf, name):
    """(address, content) of a section of an ELF"""
    sh, = struct.unpack_from("<I", elf, 0x20)
    n, si = struct.unpack_from("<2H", elf, 0x30)
    s = [struct.unpack_from("<10I", elf, sh + i * 40) for i in range(n)]
    for x in s:
        a = s[si][4] + x[0]
        if elf[a:elf.index(b"\0", a)].decode("latin1") == name:
            return x[3], elf[x[4]:x[4] + x[5]]
    raise KeyError(name)


def vu1_sets(elf):
    """The VU1 programs, as the game sends them: [(address in the micro memory, code)]. They are VIF packets (MPG) in
    .vutext; pieces that follow each other are one set."""
    _, b = section(elf, ".vutext")
    sets, i = [], 0
    while i < len(b):
        w, = struct.unpack_from("<I", b, i)
        i += 4
        if w >> 24 & 0x7F == 0x4A:
            n, a = ((w >> 16 & 0xFF) or 256) * 8, (w & 0xFFFF) * 8
            if sets and a == sets[-1][0] + len(sets[-1][1]):
                sets[-1][1] += b[i:i + n]
            else:
                sets.append([a, b[i:i + n]])
            i += n
    return [(a, bytes(c)) for a, c in sets]


def text(elf, address, size):
    """what the executable holds at an address of the EE"""
    ph, n = struct.unpack_from("<I", elf, 0x1C)[0], struct.unpack_from("<H", elf, 0x2C)[0]
    for i in range(n):
        t, o, va, _, fs = struct.unpack_from("<5I", elf, ph + i * 32)
        if t == 1 and va <= address and address + size <= va + fs:
            return elf[o + address - va:o + address - va + size]
    return b""


def module(irx, base):
    """a module of the IOP (relocatable ELF), as it is in memory at base"""
    ph, sh = struct.unpack_from("<2I", irx, 0x1C)
    pn, sn = struct.unpack_from("<H", irx, 0x2C)[0], struct.unpack_from("<H", irx, 0x30)[0]
    for i in range(pn):
        t, o, _, _, fs, ms = struct.unpack_from("<6I", irx, ph + i * 32)
        if t == 1:
            m = bytearray(irx[o:o + fs]) + bytearray(ms - fs)
    high = []
    for i in range(sn):
        s = struct.unpack_from("<10I", irx, sh + i * 40)
        if s[1] != 9:
            continue
        for k in range(s[5] // 8):
            o, info = struct.unpack_from("<2I", irx, s[4] + k * 8)
            w, t = struct.unpack_from("<I", m, o)[0], info & 0xFF
            if t == 2:  # a word
                w = w + base & 0xFFFFFFFF
            elif t == 4:  # a jump
                w = w & 0xFC000000 | (w & 0x3FFFFFF) + (base >> 2) & 0x3FFFFFF
            elif t == 5:  # the upper half waits for the lower one: it takes its carry
                high.append((o, w))
                continue
            elif t == 6:
                low = ((w & 0xFFFF) ^ 0x8000) - 0x8000
                for ho, hw in high:
                    v = ((hw & 0xFFFF) << 16) + low + base
                    struct.pack_into("<I", m, ho, hw & 0xFFFF0000 | v + 0x8000 >> 16 & 0xFFFF)
                high = []
                w = w & 0xFFFF0000 | w + base & 0xFFFF
            else:
                raise ValueError("relocation %d" % t)
            struct.pack_into("<I", m, o, w)
    return bytes(m)


class Disc:
    def __init__(self, files):
        self.files, self.elf = files, files["SLES_523.72"]
        self.sets = vu1_sets(self.elf)
        self.modules = [(b, module(files[n], b)) for n, b in MODULES]

    def micro(self, k):
        """the 16 KB of the micro memory with the set k alone"""
        a, c = self.sets[k]
        return bytes(a) + c + bytes(16384 - a - len(c))

    def iop(self, address, size):
        for b, m in self.modules:
            if b <= address and address + size <= b + len(m):
                return m[address - b:address - b + size]
        return b""
