# tail99.py <listes.bin>... : from the end of the halves to the end of the list, by how far apart they end; and what the way to the second half costs
import sys
from walk97 import load
L=[l for p in sys.argv[1:] for l in load(p)[20:] if l['twin']]
b={}
for l in L: b.setdefault(max(-6,min(12,(l['twinEnd']-l['firstEnd'])//2000*2)),[]).append(l)
print('second - first (ms) : lists, end of the list after the first half, after the second one')
for k in sorted(b): v=b[k]; print('   %4d: %5d  %6.2f  %6.2f'%(k,len(v),sum(l['total']-l['firstEnd'] for l in v)/len(v)/1000,sum(l['total']-l['twinEnd'] for l in v)/len(v)/1000))
def fit(X,Y):
    n=len(X); mx=sum(X)/n; my=sum(Y)/n; s=sum((x-mx)**2 for x in X); a=sum((x-mx)*(y-my) for x,y in zip(X,Y))/s; e=[abs(my+a*(x-mx)-y) for x,y in zip(X,Y)]; return my-a*mx,a,sum(e)/n
c=lambda l:l['twin']
def blocks(l): return l['parts'][l['twin']]['tags']
def us(l): return l['head']+sum(p['cost'] for p in l['parts'][:l['twin']])
def qw(l): return sum(b[1]&0xFFFF for b in l['blocks'][:blocks(l)])
for n,f in(('parts',c),('blocks',blocks),('us of the first half',us),('qwords',qw)):
    a,s,e=fit([f(l) for l in L],[l['scan'] for l in L]); print('scan = %.2f ms + %.2f us for each of the %s: off by %.2f ms'%(a/1000,s,n,e/1000))
prev=None; e=[]; e2=[]; r=None
for l in L:
    if prev: e.append(abs(prev['scan']/prev['twin']*l['twin']-l['scan']))
    if r is not None: e2.append(abs(r*l['twin']+2000-l['scan']))
    x=(l['scan']-2000)/l['twin']; r=x if r is None else r+(x-r)*.1; prev=l
print('as now, from the list before: off by %.2f ms; 2 ms and a smoothed rate: %.2f ms'%(sum(e)/len(e)/1000,sum(e2)/len(e2)/1000))
