#!/usr/bin/env python3
"""The English voices, for the option voix of the port: taken from the American disc (SLUS-20776), for a game that is the
European one (SLES-52372).

    python3 -I voix.py <european.iso> <american.iso> <voix-anglaises.bin>

The file is the header of the American SOUNDS.PAK, as it is, then its English banks in the order of their table. The banks
that both discs have must be the same byte for byte: the port goes on reading them on the European disc (src/languages.cpp)."""
import hashlib, mmap, os, struct, sys

TABLE, MARK = 600, 0x19000000


def sounds(path, program, which):
    """(the image, where its banks are, the header, [(name, where, size)])"""
    f = open(path, "rb")
    m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    if m[32768:32774] != b"\x01CD001":
        sys.exit("%s n'est pas une image de disque (.iso)." % path)
    at, size = struct.unpack_from("<I", m, 32768 + 158)[0] * 2048, struct.unpack_from("<I", m, 32768 + 166)[0]
    files, o = {}, 0
    while o < size:
        n = m[at + o]
        if not n:
            o = (o // 2048 + 1) * 2048
            continue
        r = m[at + o:at + o + n]
        files[r[33:33 + r[32]].decode("latin1").split(";")[0]] = struct.unpack_from("<I", r, 2)[0] * 2048, struct.unpack_from("<I", r, 10)[0]
        o += n
    if program not in files or "SOUNDS.PAK" not in files:
        sys.exit("%s n'est pas le disque %s de Spider-Man 2 sur PS2." % (path, which))
    at, size = files["SOUNDS.PAK"]
    head, = struct.unpack_from("<I", m, at + 24)
    count, = struct.unpack_from("<H", m, at + 76)
    banks = []
    for i in range(count):
        name, mark, where, n = struct.unpack_from("<28s3I", m, at + TABLE + 40 * i)
        if mark != MARK or head + where + n > size or at + head + where + n > len(m):
            sys.exit("%s est abîmé ou incomplet (SOUNDS.PAK)." % path)
        banks.append((name.split(b"\0")[0].decode("latin1"), at + head + where, n))
    return m, m[at:at + head], banks


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    eu, _, own = sounds(sys.argv[1], "SLES_523.72", "européen (SLES-52372)")
    us, head, english = sounds(sys.argv[2], "SLUS_207.76", "américain (SLUS-20776)")
    own = {n: (a, s) for n, a, s in own}
    voices = [b for b in english if b[0] not in own]
    for name, a, n in english:
        if name not in own:
            if not name.endswith("_EN"): sys.exit("Banque inconnue sur le disque américain : %s." % name)
            continue
        b, k = own[name]
        if k != n or hashlib.sha1(memoryview(eu)[b:b + k]).digest() != hashlib.sha1(memoryview(us)[a:a + n]).digest():
            sys.exit("La banque %s n'est pas la même sur les deux disques." % name)
    out = sys.argv[3]
    with open(out + ".part", "wb") as f:
        f.write(head)
        for name, a, n in voices: f.write(memoryview(us)[a:a + n])
    os.replace(out + ".part", out)
    print("%s : %d banques anglaises, %d Mo (les %d autres sont les mêmes sur les deux disques)" % (out, len(voices), os.path.getsize(out) // 1000000, len(english) - len(voices)))


main()
