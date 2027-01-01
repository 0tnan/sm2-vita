# bias98.py <listes.bin>... : what the cut expected of each half, and what it took
import sys
from walk97 import load
for path in sys.argv[1:]:
    L=[l for l in load(path)[20:] if l['twin'] and l['parts']]; m=lambda f:sum(map(f,L))/len(L)/1000
    print('%s: %d lists | expected first %.1f second %.1f | took first %.1f second %.1f | head %.1f scan %.1f, parts before the cut %.0f | longest %.1f'%(path.split('/')[-2],len(L),m(lambda l:l['exp0']),m(lambda l:l['exp1']),m(lambda l:l['firstEnd']),m(lambda l:l['twinEnd']),m(lambda l:l['head']),m(lambda l:l['scan']),m(lambda l:l['twin'])*1000,m(lambda l:max(l['firstEnd'],l['twinEnd']))))
    before=lambda l:l['head']+sum(p['cost'] for p in l['parts'][:l['twin']]); after=lambda l:sum(p['cost'] for p in l['parts'][l['twin']:])
    print('   sum of the parts: before the cut %.1f, after %.1f; scan expected %.1f (from the second half)'%(m(before),m(after),m(lambda l:l['exp1'])-m(after)))
