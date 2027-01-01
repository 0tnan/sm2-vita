"""Union of EE block starts executed in Play! runs (sm2probe bb.*.bin dumps).

Usage: python3 -I dynblocks.py <out.txt> <bb.bin>...   -> one hex address per line
Each dump holds {u32 index, u32 size, u64 count}, index = (start & 0x1FFFFFF) >> 2.
"""
import struct
import sys


def main():
    seen = set()
    for path in sys.argv[2:]:
        d = open(path, "rb").read()
        for k in range(0, len(d), 16):
            idx, size, cnt = struct.unpack_from("<IIQ", d, k)
            if cnt:
                seen.add(idx << 2)
    with open(sys.argv[1], "w") as f:
        for a in sorted(seen):
            f.write("%08X\n" % a)
    print("%d block starts" % len(seen))


if __name__ == "__main__":
    main()
