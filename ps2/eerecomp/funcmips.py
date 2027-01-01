"""MIPS instructions executed per translated function, from the block traces
eecheck writes when built with -DEE_TRACE '-DEE_BLK(a)=ee_blk(a)'.

Usage: python3 -I funcmips.py <generated dir> <out> cap.native [...]
Block sizes come from the generated C (EE_BLK(addr); q -= n;)."""
import glob
import re
import sys
from collections import Counter


def main():
    gdir, out = sys.argv[1], sys.argv[2]
    size, owner = {}, {}
    rf = re.compile(r"^void (f_[0-9A-F]{8})\(ee_state", re.M)
    rb = re.compile(r"EE_BLK\(0x([0-9A-Fa-f]{8})u\);\s*q -= (\d+);")
    for p in sorted(glob.glob(gdir + "/ee_code*.c")):
        text = open(p).read()
        funcs = [(m.start(), m.group(1)) for m in rf.finditer(text)]
        k = 0
        for m in rb.finditer(text):
            while k + 1 < len(funcs) and funcs[k + 1][0] < m.start():
                k += 1
            a = int(m.group(1), 16)
            size[a] = int(m.group(2))
            owner[a] = funcs[k][1]
    per = Counter()
    for t in sys.argv[3:]:
        for line in open(t):
            a = int(line, 16)
            per[owner.get(a, "?")] += size.get(a, 0)
    with open(out, "w") as f:
        for n, c in per.most_common():
            f.write("%s %d\n" % (n, c))


if __name__ == "__main__":
    main()
