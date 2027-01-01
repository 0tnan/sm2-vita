"""Copy the disc image (APFS clone, copy-on-write) and replace GAME.INI in it.

Usage: python3 -I patch_gameini.py <src.iso> <dst.iso> <new GAME.INI>
The new file must fit in GAME.INI's 2048-byte sector; its size is patched in
the root directory record. The source image is never modified.
"""
import os, struct, subprocess, sys

src, dst, ini = sys.argv[1:4]
data = open(ini, "rb").read().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
assert len(data) <= 2048, "GAME.INI must stay within one sector"
if os.path.exists(dst):
    os.remove(dst)
subprocess.check_call(["cp", "-c", src, dst])
with open(dst, "r+b") as f:
    f.seek(16 * 2048)
    pvd = f.read(2048)
    assert pvd[1:6] == b"CD001"
    root = pvd[156:156 + 34]
    lba, size = struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]
    f.seek(lba * 2048)
    dirdata = f.read(size)
    off = 0
    while off < len(dirdata):
        ln = dirdata[off]
        if ln == 0:
            off = (off // 2048 + 1) * 2048
            continue
        name = dirdata[off + 33:off + 33 + dirdata[off + 32]]
        if name.upper().startswith(b"GAME.INI"):
            flba = struct.unpack_from("<I", dirdata, off + 2)[0]
            f.seek(flba * 2048)
            f.write(data + b"\0" * (2048 - len(data)))
            f.seek(lba * 2048 + off + 10)
            f.write(struct.pack("<I", len(data)) + struct.pack(">I", len(data)))
            print("GAME.INI at LBA %d, now %d bytes" % (flba, len(data)))
            break
        off += ln
    else:
        sys.exit("GAME.INI not found")
