#!/usr/bin/env python3
"""What the VU1 programs read before they write it: all that a program has to leave for the next ones.

    python3 -I vuexit.py <out.json>     for VU2C_EXIT of vu2c.py

Every program known: auto/programs.json and the micro-*.bin of the hand versions."""
import json, os, sys
P = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, P)
os.environ.pop("VU2C_EXIT", None)
HAND = {"0000a": "0", "0000b": "0", "0298": "298", "0338": "338", "0288": "288", "0308": "308", "0de8": "de8", "1260": "1260", "02a8": "2a8", "01d8": "1d8",
        "0f58": "f58", "0f88": "f88", "0ed8": "ed8", "10f8": "10f8", "1128": "1128", "0f40": "f40", "13b0": "13b0", "03e8": "3e8", "0418": "418", "2138": "2138"}
jobs = [("micro-%s.bin" % n, [int(e, 16)], [0x3D0, 0x450, 0x5F0, 0x6B0, 0x828, 0x918, 0xA38] if n == "02a8" else []) for n, e in HAND.items()]
jobs += [("auto/%s.micro" % x["name"], [x["entry"]], x["jr"]) for x in json.load(open(os.path.join(P, "auto/programs.json"))) if x.get("ok")]
import vu2c
who = {}
for f, entries, jr in jobs:
    os.environ["VU2C_JR"] = ",".join("%x" % j for j in jr)
    g = vu2c.Gen(open(os.path.join(P, f), "rb").read(), entries)
    g.explore()
    os.environ["VU2C_JR"] = ""
    g.live_exit = frozenset()
    g.liveness()
    for n in g.names(g.at_entry):
        who.setdefault(n, []).append(f)
kept = set(who) | {"vi%d" % r for r in range(1, 16)}
json.dump(sorted(kept), open(sys.argv[1], "w"))
rows = {}
for n in kept:
    r, _, c = n.partition("."); rows.setdefault(r, []).append(c)
key = lambda r: (r[:2] != "vf", int(r[2:]) if r[:2] in ("vf", "vi") else 99, r)
print(len(jobs), "programs;", " ".join("%s%s" % (r, "." + "".join(c for c in "xyzw" if c in rows[r]) if rows[r] != [""] else "") for r in sorted(rows, key=key)))
rare = {n: w for n, w in who.items() if len(w) <= 2 and n[:2] == "vf"}
print("read by one or two programs only:", len(rare), sorted(rare)[:40])
