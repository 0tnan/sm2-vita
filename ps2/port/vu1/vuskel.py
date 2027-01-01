#!/usr/bin/env python3
"""The skeleton of a VU1 program: all of it but its loops over the vertices.

    python3 -I vuskel.py <micro.bin> <out.c> <name> <starts,comma> <head-after,comma>

uint32_t <name>(vu_state*, uint32_t* mem, uint32_t entry) runs the program from entry until
 - the head of a batch of vertices: returns its address | 1. Whoever called does what the loop would, moves the ring of
   the batches' addresses on, and goes on from the address after the loop;
 - the end of a run (E bit): returns where the next one starts.
The starts are those of the first run; those of the others are found. Used by ../port/src/vu1_scene.cpp."""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vu2c, vulive
from vu2c import decode_upper, decode_lower, BRANCHES

NOP_UPPER = 0x000002FF
NOP_LOWER = 0x8000033C  # move vf00, vf00


class Skeleton(vu2c.Gen):
    def __init__(self, code, starts, heads):
        code = bytearray(code)
        self.heads = heads
        for h in heads:  # an end there, and nothing before it
            struct.pack_into("<IIII", code, h, NOP_LOWER, NOP_UPPER | 1 << 30, NOP_LOWER, NOP_UPPER)
        super().__init__(bytes(code), [])
        self.entries = sorted(set(starts) | set(heads.values()))
        while 1:  # the runs that follow
            self.explore()
            more = {p + 16 for p in self.seen if code[p + 7] >> 6 & 1 and p not in heads} - set(self.entries)
            if not more:
                break
            self.entries = sorted(set(self.entries) | more)


def skeleton(code, name, starts, heads):
    """heads: {head of a batch: address after its loop}"""
    vu2c.EXIT = "all"
    g = Skeleton(code, starts, heads)
    g.live_exit = vulive.ALL
    # what the loops use besides, and that the code before leaves alone, is not touched: only what is written goes back
    src = g.run(name)
    vu2c.EXIT = None
    src = src.replace("void %s(" % name, "uint32_t %s(" % name, 1).replace("{\n  const float32x4_t VF0", "{\n  uint32_t next = 0;\n  const float32x4_t VF0", 1)
    for h in heads:
        a = "s->pad[0] = 0x%04x; goto L_exit;" % (h + 16)
        assert src.count(a) == 1, "head %04x: %d" % (h, src.count(a))
        src = src.replace(a, "next = 0x%04x; goto L_exit;" % (h | 1))
    src = src.replace("s->pad[0] = ", "next = ")
    i = src.rindex("\n}")
    src = src[:i] + "\n  return next;" + src[i:]
    return src, g


if __name__ == "__main__":
    code = open(sys.argv[1], "rb").read()
    heads = {int(a, 16): int(b, 16) for a, b in (x.split("-") for x in sys.argv[5].split(","))}
    src, g = skeleton(code, sys.argv[3], [int(x, 16) for x in sys.argv[4].split(",")], heads)
    open(sys.argv[2], "w").write(src)
    print("%s: %d pairs, starts %s" % (sys.argv[2], len(g.seen), " ".join("%04x" % x for x in g.entries)))
