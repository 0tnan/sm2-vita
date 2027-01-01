#!/usr/bin/env python3
"""vif_callbacks.py <state.zip>...: functions the game runs at the VIF1 interrupts of one image
(list at 0x612338, handler 0x517AF8): node = function, argument, next"""
import collections, struct, sys, zipfile
for p in sys.argv[1:]:
    r = zipfile.ZipFile(p).read("ram"); u = lambda a: struct.unpack_from("<I", r, a & 0x1FFFFFF)[0]
    print(p, "done %d of %d" % (u(0x61231C), u(0x612320)), "head %08X" % u(0x612338), "around", " ".join("%08X" % u(0x612318 + 4 * i) for i in range(16)))
    n, seen, c, order = u(0x612338), set(), collections.Counter(), []
    while n and n not in seen and len(seen) < 400:
        seen.add(n); f = u(n); c[f] += 1; order.append((f, u(n + 4), n)); n = u(n + 8)
        if not 0x100000 <= f < 0x5A2000: break
    print(len(order), "nodes;", " ".join("%08X x%d" % x for x in c.most_common(20)))
    print("  ", " ".join("%X(%X)" % (f, a) for f, a, _ in order[:45]))
