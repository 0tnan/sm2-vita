#!/usr/bin/env python3
"""Work per game frame of runcfg.sh runs, side by side.

    python3 -I tools/cfg_report.py probe/runs/cfg-base probe/runs/cfg-xxx ...

For each run: the two block-count dumps (bb.*.bin) give the EE instructions
between them, wait loops excluded (small blocks that branch back to their
own start and only load, compare, shift or branch), and the number of game
frames: the most common execution count (thousands of blocks run once per
frame); the [BBDUMP] lines give vblanks and VU1 instructions over the same
span. The GS draw sequence (gsseq.*.txt, tools/gs_seq.py) gives triangles,
pixels, target changes and GXM scenes per drawn frame. (The probe's
triangle counter does not line up with frames: not used.)"""
import glob
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gs_seq  # noqa: E402

ELF = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'disc', 'SLES_523.72')


def load_elf(path):
    d = open(path, 'rb').read()
    phoff, = struct.unpack_from('<I', d, 28)
    phnum, = struct.unpack_from('<H', d, 44)
    segs = []
    for i in range(phnum):
        p = struct.unpack_from('<8I', d, phoff + i * 32)
        if p[0] == 1:
            segs.append((p[2], d[p[1]:p[1] + p[4]]))
    return segs


SEGS = load_elf(ELF)


def word(addr):
    for base, data in SEGS:
        if base <= addr < base + len(data) - 3:
            return struct.unpack_from('<I', data, addr - base)[0]
    return None


LOADS = {0x20, 0x21, 0x23, 0x24, 0x25, 0x27, 0x37, 0x1A, 0x1B, 0x1E}  # lb lh lw lbu lhu lwu ld ldl ldr lq
CMP_IMM = {0x0A, 0x0B, 0x0C, 0x0D, 0x0F, 0x09, 0x19}  # slti sltiu andi ori lui addiu daddiu
BRANCH = {0x04, 0x05, 0x06, 0x07, 0x14, 0x15, 0x16, 0x17, 0x01}


def is_spin(start, size):
    """small block ending in a branch back to its own start, made only of
    loads, compares and branches (a busy wait)"""
    if size > 12:
        return False
    back = False
    for k in range(size):
        w = word(start + 4 * k)
        if w is None:
            return False
        op = w >> 26
        if w == 0:
            continue
        if op in BRANCH:
            off = w & 0xFFFF
            off = off - 0x10000 if off & 0x8000 else off
            if start + 4 * k + 4 + 4 * off == start:
                back = True
            continue
        if op in LOADS or op in CMP_IMM:
            continue
        if op == 0 and (w & 0x3F) in (0x2A, 0x2B, 0x24, 0x25, 0x00, 0x02, 0x03, 0x2D, 0x21):  # slt sltu and or sll srl sra daddu addu
            continue
        if op == 0x12 or op == 0x11:  # cop2/cop1 moves (VU0 status polls)
            continue
        return False
    return back


def dump(path):
    d = open(path, 'rb').read()
    out = {}
    for i in range(0, len(d), 16):
        idx, size, cnt = struct.unpack_from('<IIQ', d, i)
        out[idx] = (size, cnt)
    return out


def ee_between(a, b):
    """EE instructions, of which in wait loops, and game frames"""
    from collections import Counter
    da, db = dump(a), dump(b)
    total = spin = 0
    counts = Counter()
    for idx, (size, cnt) in db.items():
        c = cnt - da.get(idx, (0, 0))[1]
        if c <= 0:
            continue
        n = size * c
        total += n
        if c >= 10:
            counts[c] += 1
        if is_spin(idx << 2, size):
            spin += n
    return total, spin, counts.most_common(1)[0][0]


def probe_lines(err):
    out = []
    for line in open(err):
        if line.startswith('[PROBE] t='):
            out.append({k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', line)})
        m = re.match(r'\[BBDUMP\] t=(\d+) file=(\S+)', line)
        if m:
            out.append({'bb': int(m.group(1))})
    return out


def report(run):
    bbs = sorted(glob.glob(os.path.join(run, 'bb.*.bin')))
    seqs = sorted(glob.glob(os.path.join(run, 'gsseq.*.txt')))
    if len(bbs) < 2 or not seqs:
        return None
    total, spin, nframes = ee_between(bbs[0], bbs[1])
    dumps = [{k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', l)} for l in open(os.path.join(run, 'err.txt')) if l.startswith('[BBDUMP]')]
    a, b = dumps[0], dumps[1]
    vbl = b['vbl'] - a['vbl']
    rows = gs_seq.load(seqs[0])
    disp, fr = gs_seq.frames(rows)
    n = len(fr)
    tri = sum(r['count'] for f in fr for r in f if r['prim'] >> 16 == 3) / n
    spr = sum(r['count'] for f in fr for r in f if r['prim'] >> 16 == 2) / n
    px = sum(r['pixels'] for f in fr for r in f) / n
    surf = lambda r: (r['fbp'], r['fbw'], gs_seq.family(r['psm']))
    disp_px = sum(r['pixels'] for f in fr for r in f if r['fbp'] in disp and r['fbw'] < 32) / n
    changes = sum(sum(1 for x, y in zip(f, f[1:]) if surf(x) != surf(y)) for f in fr) / n
    conv = sum(sum(1 for r in f if gs_seq.conversion(r)) for f in fr) / n
    scenes = sum(len(gs_seq.regroup([r for r in f if not gs_seq.conversion(r)])[0]) for f in fr) / n
    fpv = nframes / vbl
    return dict(fps=50 * fpv, ee=(total - spin) / vbl / fpv / 1e6, spin=100.0 * spin / total, vu1=(b['vu1'] - a['vu1']) / 2 / vbl / fpv / 1e6,
                tri=tri / 1e3, spr=spr, px=px / 1e6, disp_px=disp_px / 1e6, other_px=(px - disp_px) / 1e6, changes=changes, conv=conv, scenes=scenes,
                frames=n)


def main():
    rows = []
    for run in sys.argv[1:]:
        r = report(run)
        rows.append((os.path.basename(run.rstrip('/')), r))
    cols = [('fps', 'img/s Play!', '%.1f'), ('ee', 'EE M/img', '%.2f'), ('vu1', 'VU1 Mpaires', '%.2f'), ('tri', 'K tri', '%.1f'),
            ('spr', 'sprites', '%.0f'), ('px', 'M px', '%.2f'), ('disp_px', 'affich.', '%.2f'), ('other_px', 'autres', '%.2f'),
            ('changes', 'chgts', '%.0f'), ('conv', 'conv.', '%.0f'), ('scenes', 'scenes', '%.1f')]
    print('| run | ' + ' | '.join(c[1] for c in cols) + ' |')
    print('|---' * (len(cols) + 1) + '|')
    base = rows[0][1]
    for name, r in rows:
        if not r:
            print('| %s | (incomplete) |' % name)
            continue
        cells = []
        for k, _, fmt in cols:
            s = fmt % r[k]
            if base and r is not base and k in ('ee', 'vu1', 'tri', 'px', 'disp_px', 'other_px', 'scenes') and base[k]:
                s += ' (%+.0f %%)' % (100.0 * (r[k] - base[k]) / base[k])
            cells.append(s)
        print('| %s | %s |' % (name, ' | '.join(cells)))


if __name__ == '__main__':
    main()
