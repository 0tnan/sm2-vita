#!/usr/bin/env python3
"""What the port needs of the game, made from its disc and recette.json.

    python3 -I applique.py <game.iso> [folder of the project]

Writes ps2/disc, the VU1 programs (ps2/vu), the blocks of the IOP (ps2/port/iop/blocks) and those of the JIT's cache
(ps2/port/blocs/blocs.bin). Files that are already there and differ are left alone, and named."""
import json, os, struct, sys
P = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, P)
import disque


def main():
    r = json.load(open(P + "/recette.json"))
    try:
        files = disque.iso_files(sys.argv[1])
        for n, (size, h) in r["disc"].items():
            if n not in files:
                raise disque.WrongDisc("il manque %s : ce n'est pas le disque européen de Spider-Man 2 (SLES-52372)" % n)
            if disque.sha1(files[n]) != h:
                raise disque.WrongDisc("%s est différent : il faut le disque européen d'origine (SLES-52372), non modifié" % n)
    except disque.WrongDisc as e:
        sys.exit("Ce disque ne convient pas : %s." % e)
    D = disque.Disc(files)
    R = os.path.join(sys.argv[2] if len(sys.argv) > 2 else P + "/../../..", "ps2")
    made, kept = 0, []

    def wr(name, data):
        nonlocal made
        p = os.path.join(R, name); os.makedirs(os.path.dirname(p), exist_ok=True)
        if os.path.exists(p):
            if open(p, "rb").read() != data: kept.append(name)
            return
        open(p, "wb").write(data); made += 1

    for n, b in files.items(): wr("disc/" + n, b)
    for n, k in r["micro"].items(): wr("vu/" + n, D.micro(k))
    wr("vu/auto/programs.json", json.dumps(r["programs"], indent=1).encode())
    wr("vu/auto/exit.json", json.dumps(r["exit"]).encode())
    wr("port/iop/blocks/disque.blk", b"".join(struct.pack("<2I", b, n) + (bytes.fromhex(w[0]) if w else D.iop(b, 4 * n)) for b, n, *w in r["iop"]))
    out = []
    for kind, a, x, n, *s in r["cache"]:
        if kind == 2: c = D.micro(s[0])[a:a + 4 * n]
        elif kind == 1: c = D.elf[s[0]:s[0] + 4 * n]
        elif s: c = bytes.fromhex(s[0])
        else: c = D.iop(a, 4 * n) if kind == 0 else disque.text(D.elf, a, 4 * n)
        assert len(c) == 4 * n, (kind, hex(a))
        out.append(struct.pack("<4I", kind, a, x, n) + c)
    wr("port/blocs/blocs.bin", b"".join(out))
    print("%d files made from the disc" % made + (", %d others left as they were: %s" % (len(kept), " ".join(kept[:6])) if kept else ""))


main()
