"""Weight the A9-model cost per function by the real share of each function
in the frame (city profile), instead of by capture size.

Usage: python3 -I a9weigh.py <cityprof.txt> <arm_per_f> <mips_per_f> [top]
  cityprof.txt: funcprof.py output (function, % of all EE instructions)
  arm_per_f:    a9ee.py with A9_FUNCS=file (ARM instructions per symbol)
  mips_per_f:   funcmips.py output (MIPS instructions per function)
The idle loop (0050476C) is left out: the port waits instead of spinning.
ee_call/ee_jump/memcpy/memset are spread over all functions."""
import re
import sys

IDLE = "0050476C"


def main():
    prof = {}
    for line in open(sys.argv[1]):
        m = re.match(r"([0-9A-F]{8})\s+([\d.]+) %", line)
        if m and m.group(1) != IDLE:
            prof[m.group(1)] = float(m.group(2))
    arm = {}
    for line in open(sys.argv[2]):
        n, c = line.split()
        arm[n] = int(c)
    mips = {}
    for line in open(sys.argv[3]):
        n, c = line.split()
        if n.startswith("f_"):
            mips[n[2:]] = int(c)
    top = int(sys.argv[4]) if len(sys.argv) > 4 else 30
    shared = sum(arm.get(n, 0) for n in ("ee_call", "ee_jump", "memcpy", "memset"))
    own = sum(c for n, c in arm.items() if n.startswith("f_"))
    spread = 1 + shared / max(own, 1)
    tot = sum(prof.values())
    rows = []
    cov = 0.0
    acc = 0.0
    for f, pct in sorted(prof.items(), key=lambda x: -x[1]):
        m = mips.get(f, 0)
        a = arm.get("f_" + f, 0)
        if m >= 50:
            e = a / m * spread
            w = pct / tot
            cov += w
            acc += w * e
            rows.append((f, pct, m, a, e))
    print("non-idle work covered by captures: %.1f %%" % (100 * cov))
    print("dispatch/copy overhead spread: x%.3f" % spread)
    print("weighted E (frame mix): %.2f" % (acc / cov))
    print("\n%-9s %7s %8s %9s %6s" % ("function", "% all", "MIPS", "ARM", "E"))
    for f, pct, m, a, e in rows[:top]:
        print("%-9s %6.2f%% %8d %9d %6.2f" % (f, pct, m, a, e))


if __name__ == "__main__":
    main()
