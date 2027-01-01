"""Per-thread x86 instruction rates between two [ICOUNT] sampler lines.

Usage: python3 icount_delta.py <err.txt> <from_t_ms> <to_t_ms>
       python3 icount_delta.py <err.txt> last <seconds>
Prints, for every guest thread slot (named by the first function it ran),
instructions per flip and per second, and rep-moved elements per flip.
"""
import re
import sys

LINE = re.compile(r"^\[ICOUNT\] t=(\d+) flips=(\d+) nodraw=(\d)(?: paced=(\d))?(.*)$")


def parse(path):
    rows = []
    with open(path, errors="replace") as fh:
        for line in fh:
            m = LINE.match(line)
            if not m:
                continue
            slots = {}
            for part in m.group(5).split("|")[1:]:
                f = part.split()
                slots[f[0]] = [int(x) for x in f[1:]]
            rows.append((int(m.group(1)), int(m.group(2)), int(m.group(3)), slots,
                         int(m.group(4) or 0)))
    return rows


def main():
    rows = parse(sys.argv[1])
    if sys.argv[2] == "last":
        b = rows[-1]
        a = next(r for r in reversed(rows) if r[0] <= b[0] - float(sys.argv[3]) * 1000)
    else:
        a = min(rows, key=lambda r: abs(r[0] - int(sys.argv[2])))
        b = min(rows, key=lambda r: abs(r[0] - int(sys.argv[3])))
    dt = (b[0] - a[0]) / 1000.0
    df = b[1] - a[1]
    print("t %d..%d ms (%.1f s), flips %d (%.1f/s), nodraw %d..%d, paced %d..%d"
          % (a[0], b[0], dt, df, df / dt, a[2], b[2], a[4], b[4]))
    for k, v in b[3].items():
        u = a[3].get(k, [0] * len(v))
        d = [v[i] - u[i] for i in range(len(v))]
        print("  %s  insns/flip %12.0f  insns/s %14.0f  rep/flip %10.0f"
              % (k, d[0] / max(df, 1), d[0] / dt, d[2] / max(df, 1)))


if __name__ == "__main__":
    main()
