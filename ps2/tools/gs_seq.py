#!/usr/bin/env python3
"""GS draw sequence of one Play! run (probe action "gsseq", gsseq.<ms>.txt):
in which order the game draws into its render targets and reads them back as
textures, and how few GXM scenes the same frame could use.

    python3 -I tools/gs_seq.py probe/runs/gsseq/gsseq.*.txt [-v]

Each line of the file is a run of primitives with the same GS state (target,
Z buffer, tests, texture, blending, primitive type). Frames are cut where
drawing moves to the other display buffer (the two targets with the most
pixels, drawn alternately).

Scenes: a GXM scene draws into one target, so the GS order as is needs one
scene per target change. Draws into different targets can be reordered when
neither reads (as a texture) what the other writes, and they don't share a
Z buffer that one of them writes. Greedy regrouping: each draw joins the
last scene of its target if no later scene holds something it must follow;
otherwise it opens a new scene. A draw that samples its own target needs a
copy of it (or a new scene): counted apart."""
import sys
from collections import defaultdict


def load(path):
    rows = []
    for line in open(path):
        if line.startswith('#') or not line.strip():
            continue
        f = line.split()
        frame, zbuf, test, tex, alpha, prim = (int(x, 16) for x in f[:6])
        rows.append(dict(fbp=frame & 0x1FF, fbw=(frame >> 16) & 0x3F, psm=(frame >> 24) & 0x3F, zbp=zbuf & 0x1FF, zmsk=(zbuf >> 20) & 1,
                         zte=(test >> 16) & 1, ztst=(test >> 17) & 3, tex=tex, alpha=alpha, prim=prim, fbtex=int(f[6], 16) - 1,
                         count=int(f[7]), pixels=int(f[8])))
    return rows


PSM_NAME = {0: 'CT32', 1: 'CT24', 2: 'CT16', 0x0A: 'CT16S', 0x30: 'Z32', 0x31: 'Z24', 0x32: 'Z16', 0x3A: 'Z16S'}


def family(psm):
    """pixel layouts: CT32 and CT24 share theirs (one GXM surface, alpha
    masked); 16-bit and Z formats each have their own"""
    return {1: 0, 0x31: 0x30}.get(psm, psm)


def zwrites(r):
    return r['zte'] and r['ztst'] != 0 and not r['zmsk']  # ZTST 0 = never: nothing written


def zreads(r):
    return r['zte'] and r['ztst'] >= 2  # GEQUAL / GREATER


def conversion(r):
    """the game's small texture conversions: textured sprites into a
    2048-wide target in its texture area (PSMT8 through a palette, 2048
    pixels per state run). The source is texture data the game uploaded:
    the CPU can do them, they need no GPU scene."""
    return r['fbw'] == 32 and r['tex'] and r['pixels'] <= 4096


def frames(rows):
    pix = defaultdict(int)
    for r in rows:
        if r['fbw'] >= 8 and r['fbw'] < 32:
            pix[r['fbp']] += r['pixels']
    disp = sorted(pix, key=pix.get, reverse=True)[:2]
    dfbw = next(x['fbw'] for x in rows if x['fbp'] == disp[0] and 8 <= x['fbw'] < 32)
    out, cur, last = [], [], None
    for r in rows:
        if r['fbp'] in disp and r['fbw'] == dfbw:
            if last is not None and r['fbp'] != last:
                out.append(cur)
                cur = []
            last = r['fbp']
        cur.append(r)
    out.append(cur)
    return disp, out[1:-1]  # whole frames only


def bases(r):
    """memory the draw writes / reads, by base page (8 KB): colour target,
    Z buffer, texture (TBP0 in 256-byte blocks)"""
    w, rd = {r['fbp']}, set()
    if zwrites(r):
        w.add(r['zbp'])
    if zreads(r):
        rd.add(r['zbp'])
    if r['tex']:
        rd.add((r['tex'] & 0x3FFF) >> 5)
    if r['fbtex'] >= 0:
        rd.add(r['fbtex'])
    return w, rd


def regroup(frame):
    """scenes in order: dict(surface, rows, w, r); a draw joins the last
    scene of its surface unless a later scene holds something it must
    follow (it reads what that scene writes, writes what it reads or
    writes); otherwise it starts a new scene, placed right after the last
    scene it must follow. A draw reading its own target starts a new scene
    (on GXM: after a copy). Returns scenes, self reads."""
    scenes, selfreads = [], 0
    for r in frame:
        surf = (r['fbp'], r['fbw'], family(r['psm']))
        w, rd = bases(r)
        own = r['fbp'] in rd
        selfreads += own
        last = max((i for i, s in enumerate(scenes) if s['surface'] == surf), default=-1)
        dep = -1
        for i in range(len(scenes) - 1, -1, -1):
            s = scenes[i]
            if i == last:
                continue
            if (s['w'] & rd) or (s['r'] & w) or (s['w'] & w):
                dep = i
                break
        if last >= 0 and dep <= last and not own:
            s = scenes[last]
        else:
            # a new scene goes right after the last one it must follow (its
            # surface's last scene included), not necessarily at the end
            s = dict(surface=surf, rows=[], w=set(), r=set())
            scenes.insert(max(dep, last) + 1, s)
        s['rows'].append(r)
        s['w'] |= w
        s['r'] |= rd
    return scenes, selfreads


def name(surf, disp):
    fbp, fbw, fam = surf
    return '%s%s/%s' % ('display' if fbp in disp else 'fbp', '' if fbp in disp else fbp, PSM_NAME.get(fam, hex(fam)))


def main():
    verbose = '-v' in sys.argv
    for path in [a for a in sys.argv[1:] if not a.startswith('-')]:
        rows = load(path)
        disp, fr = frames(rows)
        print('%s: %d state runs, %d whole frames, display buffers fbp %s' % (path, len(rows), len(fr), ' / '.join(map(str, disp))))
        tot = defaultdict(float)
        for k, f in enumerate(fr):
            surf = lambda r: (r['fbp'], r['fbw'], family(r['psm']))
            changes = sum(1 for a, b in zip(f, f[1:]) if surf(a) != surf(b))
            conv = [r for r in f if conversion(r)]
            rest = [r for r in f if not conversion(r)]
            changes_rest = sum(1 for a, b in zip(rest, rest[1:]) if surf(a) != surf(b))
            scenes, selfreads = regroup(rest)
            tgt = defaultdict(lambda: [0, 0])
            for r in rest:
                tgt[surf(r)][0] += r['count']
                tgt[surf(r)][1] += r['pixels']
            vals = dict(changes=changes, conv=len(conv), conv_px=sum(r['pixels'] for r in conv), changes_rest=changes_rest, scenes=len(scenes),
                        selfreads=selfreads, px=sum(r['pixels'] for r in f))
            for key, v in vals.items():
                tot[key] += v
            if k < 2 or verbose:
                print(' frame %d: %.2f M pixels; %d target changes; %d small conversions (%d pixels); without them %d changes; regrouped: %d scenes (%d draws read their own target)' %
                      (k, vals['px'] / 1e6, changes, len(conv), vals['conv_px'], changes_rest, len(scenes), selfreads))
                for t, (n, p) in sorted(tgt.items(), key=lambda x: -x[1][1]):
                    print('   %-16s width %4d: %6d primitives, %.2f M pixels' % (name(t, disp), t[1] * 64, n, p / 1e6))
                print('   scenes: ' + ' | '.join('%s %d' % (name(s['surface'], disp), sum(r['count'] for r in s['rows'])) for s in scenes))
        n = len(fr)
        print(' mean over %d frames: %.2f M pixels, %.1f target changes, %.1f small conversions, %.1f changes without them, %.1f scenes regrouped, %.1f self reads' %
              (n, tot['px'] / n / 1e6, tot['changes'] / n, tot['conv'] / n, tot['changes_rest'] / n, tot['scenes'] / n, tot['selfreads'] / n))


if __name__ == '__main__':
    main()
