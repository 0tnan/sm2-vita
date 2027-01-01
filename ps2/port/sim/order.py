# order.py <log a> <log b> : order of image transfers, TEX0 writes and textures used, two runs
import re, sys, difflib
def read(p):
    r = []
    for l in open(p, errors='replace'):
        g = re.search(r'\[TRACE\] ((?:convert|transfer|written|tex0|palette|texels|state) .*)', l)
        if g and not g[1].startswith('texels'): r.append(g[1])
    return r
a, b = read(sys.argv[1]), read(sys.argv[2]); n = min(len(a), len(b)); print(len(a), len(b), 'events')
i = 0
while i < n and a[i] == b[i]: i += 1
print('same up to', i)
for x in range(max(0, i - 6), min(n, i + int(sys.argv[3]) if len(sys.argv) > 3 else i + 24)): print(x, '|', a[x], '|', b[x], '' if a[x] == b[x] else '   <<<')
