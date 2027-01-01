"""vu2c.py variant for hybrid hand/automatic programs (hand13b0.c).

usage: python3 -I vu2c_b.py <micro.bin> <out.c> <name> <entries,comma> <stops,comma>

Generates `uint32_t <name>(vu_state*, uint32_t* mem, uint32_t entry)`, the
plain vu2c translation started at `entry`, except that reaching a stop pc
(by a branch or by falling through, not by entering there) writes the state
back and returns that pc. Returns 0xFFFF when the microprogram ends (E bit).
Entering at a stop pc runs its code normally (used for fallbacks)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vu2c

code = open(sys.argv[1], "rb").read()
out, name = sys.argv[2], sys.argv[3]
entries = [int(x, 16) for x in sys.argv[4].split(",")]
stops = [int(x, 16) for x in sys.argv[5].split(",")] if len(sys.argv) > 5 and sys.argv[5] else []
g = vu2c.Gen(code, sorted(set(entries + stops)))
src = g.run(name)
lines = src.split("\n")
res = []
for ln in lines:
    if ln.startswith("void %s(" % name):
        ln = ln.replace("void ", "uint32_t ", 1)
    res.append(ln)
    if ln.startswith("uint32_t %s(" % name):
        pass
src = "\n".join(res)
src = src.replace("{\n  const float32x4_t VF0", "{\n  uint32_t stop_ = 0xFFFF;\n  const float32x4_t VF0", 1)
i = src.rindex("\n}")
src = src[:i] + "\n  return stop_;" + src[i:]
for x in stops:
    lab = "L_%04x:;" % x
    assert lab in src, lab
    src = src.replace("\n" + lab + "\n", "\n%s stop_ = 0x%04x; goto L_exit;\nL_%04x_e:;\n" % (lab, x, x), 1)
    src = src.replace("  case 0x%04x: goto L_%04x;" % (x, x), "  case 0x%04x: goto L_%04x_e;" % (x, x), 1)
open(out, "w").write(src)
print("%s: %d pairs, %d labels, %d stops" % (out, len(g.seen), len(g.labels), len(stops)))
