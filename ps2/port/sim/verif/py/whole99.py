# whole99.py <listes.bin>... : how much of a list is in groups that are not to be cut, and in blocks that hold several objects
import sys
from walk97 import load
for path in sys.argv[1:]:
    L=load(path)[20:]; w=0; al=0; inb=0; big=0; nb=0
    for l in L:
        P=l['parts']; al+=sum(p['cost'] for p in P); g={}
        for p in P: g.setdefault(p['place']>>16,[]).append(p)
        w+=sum(p['cost'] for q in g.values() if len(q)>1 and q[0]['whole'] for p in q)
        t={}
        for p in P: t.setdefault(p['tags'],[]).append(p)
        inb+=sum(p['cost'] for q in t.values() if len(q)>1 for p in q); big+=max(sum(p['cost'] for p in q) for q in t.values()); nb+=max(len(q) for q in t.values())
    print('%s: %d lists | in groups that are not to be cut %.0f %% | in blocks with several objects %.0f %%, the longest block %.1f ms, most objects in one %.1f'%(path.split('/')[-2],len(L),100*w/al,100*inb/al,big/len(L)/1000,nb/len(L)))
