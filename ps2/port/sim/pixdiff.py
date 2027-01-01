# pixdiff.py <dir a> <dir b> : pixels that differ between two runs' s0*.bmp
import glob, os, sys
for p in sorted(glob.glob(sys.argv[1] + '/s0*.bmp')):
    q = os.path.join(sys.argv[2], os.path.basename(p))
    if not os.path.exists(q): continue
    x, y = open(p, 'rb').read()[54:], open(q, 'rb').read()[54:]
    ds = [max(abs(x[k + c] - y[k + c]) for c in range(3)) if x[k:k + 3] != y[k:k + 3] else 0 for k in range(0, len(x), 4)]
    print(p, 'off by >2: %d, >8: %d, >32: %d of %d, max %d' % (sum(v > 2 for v in ds), sum(v > 8 for v in ds), sum(v > 32 for v in ds), len(ds), max(ds)))
