"""EE work per function from two sm2probe block-count dumps (bb.*.bin).

Usage: python3 -I funcprof.py <elf> <a.bin> <b.bin> [top]
A block's instructions count for every function whose body covers its
start (shared tails count for each); prints self work, block count, leaf flag.
"""
import os
import struct
import sys
from collections import defaultdict

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from eecfg import Program, load_dyn  # noqa: E402


def dump(path):
    d = open(path, "rb").read()
    out = {}
    for k in range(0, len(d), 16):
        idx, size, cnt = struct.unpack_from("<IIQ", d, k)
        out[idx] = (size, cnt)
    return out


def main():
    elf, a, b = sys.argv[1:4]
    top = int(sys.argv[4]) if len(sys.argv) > 4 else 40
    p = Program(elf)
    p.all_functions(load_dyn())
    owner = defaultdict(list)
    for e, f in p.funcs.items():
        for bl in f.blocks.values():
            for x in range(bl.start, bl.end + 4, 4):
                owner[x].append(e)
    da, db = dump(a), dump(b)
    w = defaultdict(int)
    tot = 0
    for idx, (size, cnt) in db.items():
        n = (cnt - da.get(idx, (0, 0))[1]) * size
        if n <= 0:
            continue
        addr = idx << 2
        tot += n
        for e in set(owner.get(addr, [])):
            w[e] += n
    print("total %d instructions" % tot)
    for e, n in sorted(w.items(), key=lambda x: -x[1])[:top]:
        f = p.funcs[e]
        print("%08X %6.2f %%  %4d blocks  calls %3d %s" % (e, 100.0 * n / tot, len(f.blocks), len(f.calls),
                                                       "leaf" if not f.calls else ""))


if __name__ == "__main__":
    main()
