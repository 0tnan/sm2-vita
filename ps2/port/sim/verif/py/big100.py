# big100.py <listes.bin>... : the longest part of each list: how long, how many programs, how many blocks of the chain it is made of
import sys,collections
from walk97 import load
for p in sys.argv[1:]:
    L=load(p)[20:]; c=collections.Counter(); s=collections.Counter(); ex={}
    for l in L:
        P=l['parts']; i=max(range(len(P)),key=lambda i:P[i]['cost']); q=P[i]
        if q['cost']<9000: continue
        e=(P[i+1]['tags'] if i+1<len(P) else len(l['blocks'])+1)-q['tags']; k='%04X'%q['entry']; c[k]+=1; s[k]+=q['cost']; 
        if q['cost']>ex.get(k,(0,))[0]: ex[k]=(q['cost'],q['programs'],q['qw'],e,i,len(P))
    print(p.split('/')[-2],len(L),'lists;',' | '.join('%s: %d lists, mean %.1f ms, most %.1f ms (%d runs, %d qw, %d blocks, part %d of %d)'%(k,n,s[k]/n/1000,ex[k][0]/1000,*ex[k][1:]) for k,n in c.most_common(5)))
