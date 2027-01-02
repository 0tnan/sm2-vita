"""GS and VU1 load per game frame between two sm2probe gs.<ms>.txt dumps.

Usage: python3 -I gs_profile.py <elf> <a.txt> <b.txt>
Frames are the DISPFB changes between the dumps. VU1 programs are matched to
the ELF's .DVP overlays by their first two instruction pairs.
"""
import re, struct, sys
from collections import defaultdict

NAMES = ["ee", "ee_idle", "vbl", "vu0", "vu1", "dispfb", "tri", "spr", "line", "iop", "iop_idle",
         "sio2rd", "sio2prs", "hlepad", "draws", "states", "pixels", "fbtex", "upload", "localcopy",
         "readback", "p_tex", "p_clut", "p_blend", "p_date", "p_atest", "p_fog", "fbswitch",
         "vu1_starts", "vu1_mpg"]

def load(path):
    ctr, alpha, vu1, rt = {}, defaultdict(int), {}, {}
    for line in open(path):
        f = line.split()
        if f[0] == "ctr":
            ctr = {n: int(v) for n, v in zip(NAMES, f[1:])}
        elif f[0] == "alpha":
            alpha[int(f[1], 16)] = int(f[2])
        elif f[0] == "vu1":
            vu1[(int(f[1], 16), f[2])] = (int(f[3]), int(f[4]))
        elif f[0] == "rt":
            rt[(int(f[1], 16), int(f[2], 16))] = tuple(int(x) for x in f[3:7])
    return ctr, alpha, vu1, rt

def overlays(elf):
    """[(vma, group, code bytes)] from .DVP.ovlytab: {name offset, LMA, VMA}
    entries; the code lives in .vutext at the LMA."""
    d = open(elf, "rb").read()
    shoff, = struct.unpack_from("<I", d, 32)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", d, 46)
    secs = [struct.unpack_from("<10I", d, shoff + i * shentsize) for i in range(shnum)]
    stro = secs[shstrndx][4]
    byname = {d[stro + s[0]:d.index(b"\0", stro + s[0])].decode(): s for s in secs}
    if ".DVP.ovlytab" not in byname: return []  # another game: no names for the programs
    tab, strtab = byname[".DVP.ovlytab"], byname[".DVP.ovlystrtab"]
    vt = byname[".vutext"]
    out = []
    for i in range(0, tab[5], 12):
        noff, lma, vma = struct.unpack_from("<III", d, tab[4] + i)
        name = d[strtab[4] + noff:d.index(b"\0", strtab[4] + noff)].decode()
        m = re.match(r"\.DVP\.overlay\.\.0x[0-9a-f]+\.(\d+)\.", name)
        size = byname[name][5] if name in byname else 0
        foff = vt[4] + (lma - vt[3])
        out.append((vma, m.group(1) if m else name, d[foff:foff + size]))
    return out

def which(ovl, addr, code):
    key = bytes.fromhex(code)
    key = b"".join(key[i:i + 4][::-1] for i in range(0, 16, 4))  # words were printed big-endian
    hits = {group for base, group, data in ovl
            if 0 <= addr - base <= len(data) - 16 and data[addr - base:addr - base + 16] == key}
    return "/".join(sorted(hits)) if hits else "?" if ovl else "at %04X" % addr

def main():
    elf, a_path, b_path = sys.argv[1:4]
    a, aa, av, ar = load(a_path)
    b, ba, bv, br = load(b_path)
    d = {k: b[k] - a.get(k, 0) for k in b}
    fr = d["dispfb"] or 1
    vbl = d["vbl"] or 1
    print("frames %d over %d vblanks" % (fr, vbl))
    prims = d["tri"] + d["spr"] + d["line"]
    rows = [
        ("GL draw calls (after batching)", d["draws"] / fr),
        ("GS state changes", d["states"] / fr),
        ("render target switches", d["fbswitch"] / fr),
        ("triangles", d["tri"] / fr),
        ("sprites", d["spr"] / fr),
        ("pixels covered (M)", d["pixels"] / fr / 1e6),
        ("textured prims %", 100.0 * d["p_tex"] / max(prims, 1)),
        ("palette (CLUT) textured prims %", 100.0 * d["p_clut"] / max(prims, 1)),
        ("alpha blended prims %", 100.0 * d["p_blend"] / max(prims, 1)),
        ("alpha test prims %", 100.0 * d["p_atest"] / max(prims, 1)),
        ("destination alpha test prims %", 100.0 * d["p_date"] / max(prims, 1)),
        ("fog prims %", 100.0 * d["p_fog"] / max(prims, 1)),
        ("framebuffer-as-texture lookups", d["fbtex"] / fr),
        ("texture upload KB", d["upload"] / fr / 1024),
        ("local-to-local copies", d["localcopy"] / fr),
        ("readbacks (local to host)", d["readback"] / fr),
        ("VU1 instruction pairs (M)", d["vu1"] / 2 / fr / 1e6),
        ("VU1 program starts", d["vu1_starts"] / fr),
        ("VU1 microcode uploaded KB", d["vu1_mpg"] / fr / 1024),
        ("EE total (M, spin included)", d["ee"] / fr / 1e6),
    ]
    for n, v in rows:
        print("  %-36s %10.2f" % (n, v))
    tot = sum(ba[k] - aa.get(k, 0) for k in ba) or 1
    print("blend formulas (ALPHA A,B,C,D -> share of blended prims):")
    sel = {0: "Cs", 1: "Cd", 2: "0"}
    csel = {0: "As", 1: "Ad", 2: "FIX"}
    for k, v in sorted(((k, ba[k] - aa.get(k, 0)) for k in ba), key=lambda kv: -kv[1])[:8]:
        if v <= 0:
            continue
        A, B, C, D = k & 3, (k >> 2) & 3, (k >> 4) & 3, (k >> 6) & 3
        print("  (%s - %s) * %s + %s   %5.1f %%" % (sel.get(A, "?"), sel.get(B, "?"), csel.get(C, "?"), sel.get(D, "?"), 100.0 * v / tot))
    if br:
        PSM = {0: "CT32", 1: "CT24", 2: "CT16", 10: "CT16S", 0x30: "Z32", 0x31: "Z24", 0x32: "Z16", 0x3a: "Z16S"}
        rows = []
        for key, v in br.items():
            u = ar.get(key, (0, 0, 0, 0))
            dv = [x - y for x, y in zip(v, u)]
            if dv[1] > 0 or dv[3] > 0:
                rows.append((key, dv))
        totpix = sum(dv[1] for _, dv in rows) or 1
        print("render targets (FRAME base page, buffer width, format, scissor): pixels/frame, share, blended, prims/frame, sampled/frame")
        for (frame, sc), (prims, pix, bpix, tex) in sorted(rows, key=lambda r: -r[1][1])[:14]:
            fbp, fbw, psm = frame & 0x1FF, ((frame >> 16) & 0x3F) * 64, (frame >> 24) & 0x3F
            print("  fbp %3d  w%4d  %-5s  %4dx%-4d  %9.0f  %5.1f %%  %5.1f %%  %7.0f  %5.1f" % (
                fbp, fbw, PSM.get(psm, hex(psm)), sc & 0xFFFF, sc >> 16, pix / fr, 100.0 * pix / totpix,
                100.0 * bpix / max(pix, 1), prims / fr, tex / fr))
    ovl = overlays(elf)
    work = []
    for key, (starts, words) in bv.items():
        s0, w0 = av.get(key, (0, 0))
        if words - w0 > 0:
            work.append((words - w0, starts - s0, key))
    total = sum(w for w, _, _ in work) or 1
    groups = defaultdict(lambda: [0, 0, set()])
    for w, s, (addr, code) in work:
        g = which(ovl, addr, code)
        groups[g][0] += w
        groups[g][1] += s
        groups[g][2].add(addr)
    print("VU1 work by microprogram (ELF overlay group): share, pairs/frame, starts/frame")
    for g, (w, s, addrs) in sorted(groups.items(), key=lambda kv: -kv[1][0]):
        print("  %-11s %5.1f %%  %9.0f  %6.1f   entry %s" % (g, 100.0 * w / total, w / 2 / fr, s / fr,
                                                          ",".join("%04x" % x for x in sorted(addrs))))

if __name__ == "__main__":
    main()
