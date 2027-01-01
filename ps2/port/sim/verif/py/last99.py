# last99.py <listes.bin>... : how long the lists really took (longest half), with percentiles
import sys
from walk97 import load,pct
A=[]
for p in sys.argv[1:]:
    v=[max(l['firstEnd'],l['twinEnd']) for l in load(p)[20:] if l['twin']]; A+=v
    print('%-28s %4d lists: mean %.1f 90 %% %.1f 95 %% %.1f 99 %% %.1f'%(p.split('/')[-2],len(v),sum(v)/len(v)/1000,pct(v,.9),pct(v,.95),pct(v,.99)))
print('%-28s %4d lists: mean %.1f 90 %% %.1f 95 %% %.1f 99 %% %.1f'%('ALL',len(A),sum(A)/len(A)/1000,pct(A,.9),pct(A,.95),pct(A,.99)))
