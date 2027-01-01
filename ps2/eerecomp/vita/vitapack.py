"""Pack the EE function captures (SM2_EE_CAP, ../caps) for the Vita bench:
python3 -I vitapack.py <allcaps.txt> <out.pak> [cityprof.txt]

The game only uses the low 32 MB of Play!'s 64 MB EE RAM, so RAM is 32 MB.
Memory is stored as patches (runs of 32-bit words that differ):
  base           RAM from zero (first capture's input)
  per capture    input RAM vs the previous capture's input, input SPR vs
                 the previous input SPR (zero for the first), then the
                 output RAM and SPR vs this capture's input.
Layout (little-endian):
  "SM2EEPK1" u32 ncaps, ram_bytes, spr_bytes, state_bytes   base patch
  per capture: char name[48], u32 func, u32 mips_lo, mips_hi, u32 weight
               (city profile share of the function, 1e-6 %),
               state_in[state_bytes], state_out[state_bytes],
               patch ram_in, patch spr_in, patch ram_out, patch spr_out
  patch: u32 nruns, then per run u32 first_word, u32 count, count words
"""
import array
import gzip
import os
import re
import struct
import sys

RAM = 32 << 20
PLAY_RAM = 64 << 20
SPR = 16 << 10
STATE = 1524  # ee_state: MIPSSTATE up to VI[16]


def read_cap(path):
    d = gzip.open(path).read()
    h = struct.unpack_from("<8I", d, 0)
    ss = h[2]
    st = d[32:32 + ss]
    ram = d[32 + ss:32 + ss + PLAY_RAM]
    spr = d[32 + ss + PLAY_RAM:32 + ss + PLAY_RAM + SPR]
    assert not any(ram[RAM:]), "capture uses RAM above 32 MB"
    return h, st[:STATE], ram[:RAM], spr


def patch(old, new):
    """Runs of differing words (gaps under 4 words are merged)."""
    a = array.array("I", old)
    b = array.array("I", new)
    out = []
    n = len(b)
    # compare page by page first: most pages are equal
    W = 1024
    i = 0
    runs = []
    for p in range(0, n, W):
        if old[p * 4:(p + W) * 4] == new[p * 4:(p + W) * 4]:
            continue
        for k in range(p, min(n, p + W)):
            if a[k] != b[k]:
                if runs and k - (runs[-1][0] + runs[-1][1]) < 4:
                    runs[-1][1] = k - runs[-1][0] + 1
                else:
                    runs.append([k, 1])
    out.append(struct.pack("<I", len(runs)))
    for s, c in runs:
        out.append(struct.pack("<II", s, c))
        out.append(b[s:s + c].tobytes())
    return b"".join(out)


def main():
    caps = [l.strip() for l in open(sys.argv[1]) if l.strip()]
    root = os.path.dirname(os.path.abspath(sys.argv[1]))
    prof = {}
    if len(sys.argv) > 3:
        for line in open(sys.argv[3]):
            m = re.match(r"([0-9A-F]{8})\s+([\d.]+) %", line)
            if m:
                prof[int(m.group(1), 16)] = float(m.group(2))
    zero_ram = bytes(RAM)
    zero_spr = bytes(SPR)
    with open(sys.argv[2], "wb") as f:
        f.write(b"SM2EEPK1" + struct.pack("<4I", len(caps), RAM, SPR, STATE))
        prev_ram = prev_spr = None
        for k, c in enumerate(caps):
            path = os.path.join(root, c)
            h, st, ram, spr = read_cap(path)
            hx, stx, ramx, sprx = read_cap(path.replace(".in.gz", ".out.gz"))
            if prev_ram is None:
                f.write(patch(zero_ram, ram))
                prev_ram, prev_spr = ram, zero_spr
            name = os.path.basename(c).replace(".in.gz", "").encode()[:47]
            mips = hx[4] | hx[5] << 32
            f.write(name.ljust(48, b"\0"))
            f.write(struct.pack("<IIII", h[1], mips & 0xFFFFFFFF, mips >> 32, int(prof.get(h[1], 0) * 1e6)))
            f.write(st + stx)
            f.write(patch(prev_ram, ram))
            f.write(patch(prev_spr, spr))
            f.write(patch(ram, ramx))
            f.write(patch(spr, sprx))
            prev_ram, prev_spr = ram, spr
            print("%3d %s %d MIPS, pack %.1f MB" % (k, name.decode(), mips, f.tell() / 1e6), flush=True)


if __name__ == "__main__":
    main()
