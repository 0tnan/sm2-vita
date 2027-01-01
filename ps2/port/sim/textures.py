# textures.py <log a> <log b> : textures and palettes whose contents differ between two runs
import collections, re, sys
def read(p):
    m = collections.OrderedDict()
    for l in open(p, errors='replace'):
        g = re.search(r'\[TRACE\] (palette|texels|texels-part) (\w{16}) (\w{8})', l)
        if g: m.setdefault((g[1].split('-')[0], g[2]), []).append((g[3], g[1]))
        elif 'another one' in l: print(p, l.strip())
    return m
a, b = read(sys.argv[1]), read(sys.argv[2]); bad = 0
for what in ('texels', 'palette'):
    common = [k for k in a if k[0] == what and k in b]
    diff = [k for k in common if not {h for h, _ in a[k]} & {h for h, _ in b[k]}]
    print(what, ':', len(common), 'in both runs,', len(diff), 'never the same')
    for k in diff[:12]:
        v = int(k[1], 16); f = lambda s, n: v >> s & (1 << n) - 1
        print('  %s ptr %05X bw %d psm %02X %dx%d cbp %05X cpsm %02X csm %d csa %d cld %d' % (k[1], f(0, 14) * 256, f(14, 6), f(20, 6), 1 << f(26, 4), 1 << f(30, 4), f(37, 14) * 256, f(51, 4), f(55, 1), f(56, 5), f(61, 3)), a[k][:3], b[k][:3])
