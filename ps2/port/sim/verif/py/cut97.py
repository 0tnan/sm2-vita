# cut97.py <listes.bin>... : where to cut a display list in two, by what is known when it starts; the long lists above all (option listes=1)
import sys,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from sched75 import load,keep,choose,index
def ends(cur,T,rate,extra=0):
    c=[p['cost'] for p in cur['parts']]; first=cur['head']+sum(c[:T])
    return max(first, extra+rate*T+sum(c[T:]))
def best(cost,head,parts,rate,extra=0):
    total=head+sum(cost); first=head; b=None; at=0
    for i in range(1,len(cost)):
        first+=cost[i-1]
        if parts[i]['whole']: continue
        l=max(first,extra+rate*i+total-first)
        if b is None or l<b: b=l; at=i
    return at
def pct(v,q): v=sorted(v); return v[min(len(v)-1,int(q*len(v)))]/1000
allR={}
for path in sys.argv[1:]:
    L=load(path); prev=None; R={}; known={}; rates={}; whole=[2000.0,2000.0]
    for n,cur in enumerate(L):
        P=cur['parts']; cur['kept']=keep(prev,cur); rate=cur['scan']/max(1,cur['twin'])
        if prev and n>20:
            add=lambda name,x:(R.setdefault(name,[]).append(x),allR.setdefault(name,[]).append(x))
            add('measured',max(cur['firstEnd'],cur['partEnd'],cur['twinEnd']))
            at=choose(prev,0,rate); add('place of the list before (now)',ends(cur,index(cur,prev['parts'][at]['place']) if at else len(P),rate))
            true=[p['cost'] for p in P]; add('perfect',ends(cur,best(true,cur['head'],P,rate),rate))
            g=whole[0]/whole[1]
            def guess(p,by,mem):
                k=known.get((p['first'],p['qw'])) if mem else None
                if k is not None: return k
                r=rates.get(p['entry']) if by else None
                return p['qw']*(r[0]/r[1] if r and r[1]>200 else g)+(3 if not by else 3)
            for name,by,mem in(('quadwords only',0,0),('quadwords, by program',1,0),('known pieces, else quadwords',0,1),('known pieces, else by program',1,1)):
                e=[guess(p,by,mem) for p in P]
                for extra in(0,1500): add('%s%s'%(name,', walk of 1.5 ms' if extra else ''),ends(cur,best(e,cur['head'],P,rate,extra),rate,extra))
            # half of the parts
            add('half of the quadwords, no scan',ends(cur,best([p['qw'] for p in P],0,P,0),rate))
        for p in P:
            k=(p['first'],p['qw']); known[k]=p['cost'] if k not in known else (known[k]*5+p['cost']*3)/8
            r=rates.setdefault(p['entry'],[0.0,0.0]); r[0]=r[0]*.995+p['cost']; r[1]=r[1]*.995+p['qw']; whole[0]=whole[0]*.9995+p['cost']; whole[1]=whole[1]*.9995+p['qw']
        prev=cur
    print('%s: %d lists'%(path.split('/')[-2],len(L)))
    for name,v in R.items(): print('   %-52s mean %5.1f  half %5.1f  90 %% %5.1f  95 %% %5.1f  99 %% %5.1f'%(name,sum(v)/len(v)/1000,*(pct(v,q) for q in(.5,.9,.95,.99))))
print('ALL'); 
for name,v in allR.items(): print('   %-52s mean %5.1f  half %5.1f  90 %% %5.1f  95 %% %5.1f  99 %% %5.1f'%(name,sum(v)/len(v)/1000,*(pct(v,q) for q in(.5,.9,.95,.99))))
