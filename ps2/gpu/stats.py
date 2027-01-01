"""Batches of VU1 group 0338 in the Play! captures: counts and value ranges
(which GXM vertex formats the inputs fit, where the outputs land)."""
import struct, sys
CAP = 50720
OFF_REGS_IN = 16 + 240
OFF_MEMIN = OFF_REGS_IN + 2 * 656 + 16384
OFF_MEMOUT = OFF_MEMIN + 16384

def s16(v):
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v

def batches(raw):
    addr = struct.unpack_from("<I", raw, 0)[0]
    vi = [s16(x) for x in struct.unpack_from("<16I", raw, OFF_REGS_IN + 32 * 16 + 16)]
    mem = struct.unpack_from("<4096I", raw, OFF_MEMIN)
    vf18 = list(struct.unpack_from("<4I", raw, OFF_REGS_IN + 18 * 16))
    vi01, vi02, vi03 = vi[1], vi[2], vi[3]
    out = []
    state = {0x288: "e288", 0x308: "next", 0x338: "run"}[addr]
    while True:
        if state == "e288":
            vi01 = s16(mem[4]); vi02 = 1; state = "init"
        if state == "again":
            vi02 = 0; state = "init"
        if state == "init":
            vi04 = s16(3 - vi01); vf18 = list(mem[0:4]); vi03 = vi01 if vi04 >= 0 else 3
            if vi02 != 1: break
            state = "next"
        if state == "next":
            vi03 = s16(vi03 - 1)
            if vi03 == 0: break
            state = "run"
        if state == "run":
            vi02 = s16(vf18[0])
            out.append(vi02 & 0x3FF)
            vf18 = vf18[1:] + vf18[:1]
            if vi03 > 0: break
            vi02 = 1
            vi01 = s16(vi01 - 3)
            if vi01 > 0:
                state = "again"; continue
            break
    return addr, mem, out

tot_v = tot_b = tot_pairs = runs = 0
rng = {}
def upd(k, v):
    lo, hi = rng.get(k, (1 << 40, -(1 << 40)))
    rng[k] = (min(lo, v), max(hi, v))
nb_hist = {}
for f in sys.argv[1:]:
    data = open(f, "rb").read()
    for r in range(len(data) // CAP):
        raw = data[r * CAP:(r + 1) * CAP]
        cycles = struct.unpack_from("<I", raw, 8)[0]
        addr, mem, bl = batches(raw)
        memo = struct.unpack_from("<4096I", raw, OFF_MEMOUT)
        runs += 1; tot_pairs += cycles // 2
        nb_hist[len(bl)] = nb_hist.get(len(bl), 0) + 1
        for b in bl:
            n = (mem[b * 4] & 0x7FFF)
            p = (b + 1 + s16(mem[4 + 1])) & 0x3FF
            tot_b += 1; tot_v += n
            upd("n", n); upd("P-B", p - b)
            for k in range(n):
                q = b + 1 + 3 * k
                for l in range(2): upd("st", struct.unpack("<i", struct.pack("<I", mem[q * 4 + l]))[0])
                for l in range(3): upd("nrm", mem[(q + 1) * 4 + l])
                pq = p + 2 * k
                for l in range(4): upd("pos%d" % l, struct.unpack("<i", struct.pack("<I", mem[pq * 4 + l]))[0])
                for l in range(4): upd("col%d" % l, struct.unpack("<i", struct.pack("<I", mem[(pq + 1) * 4 + l]))[0])
                upd("X", memo[(q + 2) * 4] / 16); upd("Y", memo[(q + 2) * 4 + 1] / 16); upd("Z", memo[(q + 2) * 4 + 2])
                upd("adc", memo[(q + 2) * 4 + 3])
print("runs %d batches %d vertices %d pairs %d  vertices/pair %.4f  batches/run %s" % (runs, tot_b, tot_v, tot_pairs, tot_v / tot_pairs, sorted(nb_hist.items())))
for k in sorted(rng): print(k, rng[k])
