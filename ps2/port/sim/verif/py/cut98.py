# cut98.py <listes.bin>... : as cut97.py, better guesses of what each part of the new list takes
import sys,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from sched75 import load,keep,choose,index
sys.argv,av=[sys.argv[0]],sys.argv[1:]
exec(open(os.path.dirname(os.path.abspath(__file__))+'/cut97.py').read().split('allR={}')[0].split('\n',3)[3])
from bisect import bisect_left
allR={}
def table(name,R):
    print(name)
    for n,v in R.items(): print('   %-46s mean %5.1f  half %5.1f  90 %% %5.1f  95 %% %5.1f  99 %% %5.1f'%(n,sum(v)/len(v)/1000,*(pct(v,q) for q in(.5,.9,.95,.99))))
for path in av:
    L=load(path); prev=None; R={}; rates={}; whole=[2000.,2000.]; sig={}; full={}
    for n,cur in enumerate(L):
        P=cur['parts']; cur['kept']=keep(prev,cur); rate=cur['scan']/max(1,cur['twin'])
        if prev and n>20:
            add=lambda name,x:(R.setdefault(name,[]).append(x),allR.setdefault(name,[]).append(x))
            at=choose(prev,0,rate); add('now',ends(cur,index(cur,prev['parts'][at]['place']) if at else len(P),rate))
            true=[p['cost'] for p in P]; add('perfect',ends(cur,best(true,cur['head'],P,rate),rate))
            g=whole[0]/whole[1]
            def byrate(p):
                r=rates.get(p['entry']); return p['qw']*(r[0]/r[1] if r and r[1]>200 else g)+3
            # next one of the list before with the same work
            where={}
            for i,p in enumerate(prev['parts']): where.setdefault((p['entry'],p['programs'],p['qw']),[]).append(i)
            for win in(32,10**6):
                e=[]; nxt=0; hit=0
                for p in P:
                    w=where.get((p['entry'],p['programs'],p['qw'])); c=None
                    if w:
                        k=bisect_left(w,nxt)
                        if k<len(w) and w[k]<nxt+win: c=prev['kept'][w[k]]; nxt=w[k]+1
                    if c is None: c=sig.get((p['entry'],p['programs'],p['qw']))
                    if c is None: c=byrate(p)
                    else: hit+=p['cost']
                    e.append(c)
                add('same work: list before (%s), else ever, else rate'%('32' if win==32 else 'all'),ends(cur,best(e,cur['head'],P,rate),rate))
            e=[sig.get((p['entry'],p['programs'],p['qw']),None) for p in P]; e=[byrate(p) if c is None else c for p,c in zip(P,e)]
            add('same work ever, else rate',ends(cur,best(e,cur['head'],P,rate),rate))
            e=[full.get((p['first'],p['programs'],p['qw']),None) or sig.get((p['entry'],p['programs'],p['qw']),None) or byrate(p) for p in P]
            add('same place and work, same work, rate',ends(cur,best(e,cur['head'],P,rate),rate))
            # the total only: the fraction of the work before the cut, on the list before's place
            tn=sum(e)+cur['head']; add('error of the total, %',abs(tn-cur['head']-sum(true))/sum(true)*1e5)
        for p in P:
            for d,k in((sig,(p['entry'],p['programs'],p['qw'])),(full,(p['first'],p['programs'],p['qw']))): d[k]=p['cost'] if k not in d else (d[k]*5+p['cost']*3)/8
            r=rates.setdefault(p['entry'],[0.,0.]); r[0]=r[0]*.995+p['cost']; r[1]=r[1]*.995+p['qw']; whole[0]=whole[0]*.9995+p['cost']; whole[1]=whole[1]*.9995+p['qw']
        prev=cur
    if len(av)<3: table(path,R)
table('ALL',allR)
