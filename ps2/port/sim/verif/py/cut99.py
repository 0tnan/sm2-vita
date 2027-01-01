# cut99.py <listes.bin>... : the second thread decides on its way where it starts, from what it has seen of the new list and a guess of what is left
import sys,os; sys.path.insert(0,os.path.dirname(os.path.abspath(__file__)))
from sched75 import load,keep,choose,index
sys.argv,av=[sys.argv[0]],sys.argv[1:]
exec(open(os.path.dirname(os.path.abspath(__file__))+'/cut97.py').read().split('allR={}')[0].split('\n',3)[3])
from bisect import bisect_left
allR={}
def table(name,R):
    print(name)
    for n,v in R.items(): print('   %-58s mean %5.1f  half %5.1f  90 %% %5.1f  95 %% %5.1f  99 %% %5.1f'%(n,sum(v)/len(v)/1000,*(pct(v,q) for q in(.5,.9,.95,.99))))
for path in av:
    L=load(path); prev=None; R={}; rates={}; whole=[2000.,2000.]; sig={}
    for n,cur in enumerate(L):
        P=cur['parts']; cur['kept']=keep(prev,cur); rate=cur['scan']/max(1,cur['twin'])
        def guess(p):
            c=sig.get((p['entry'],p['programs'],p['qw']))
            if c is None:
                r=rates.get(p['entry']); c=p['qw']*(r[0]/r[1] if r and r[1]>200 else whole[0]/whole[1])+3
            return c
        e=[guess(p) for p in P]
        if prev and n>20:
            add=lambda name,x:(R.setdefault(name,[]).append(x),allR.setdefault(name,[]).append(x))
            at=choose(prev,0,rate); add('now',ends(cur,index(cur,prev['parts'][at]['place']) if at else len(P),rate))
            true=[p['cost'] for p in P]; add('perfect',ends(cur,best(true,cur['head'],P,rate),rate))
            add('all known before: same work, else rate',ends(cur,best(e,cur['head'],P,rate),rate))
            # what is left: function of i, the part that comes, and of what was seen
            def online(left):
                acc=cur['head']; last=None
                for i in range(1,len(P)):
                    acc+=e[i-1]
                    if P[i]['whole']: continue
                    last=i
                    if acc>=left(i,acc)+rate*i: return i
                return last or len(P)
            pe=prev['est']; tail=[0]*(len(pe)+1)
            for i in range(len(pe)-1,-1,-1): tail[i]=tail[i+1]+pe[i]
            totalPrev=tail[0]; qwPrev=sum(p['qw'] for p in prev['parts']); qw=sum(p['qw'] for p in P); nPrev=len(pe); prPrev=sum(p['programs'] for p in prev['parts']); pr=sum(p['programs'] for p in P)
            add('on the way, total of the list before',ends(cur,online(lambda i,a:totalPrev+cur['head']-a),rate))
            add('on the way, total x quadwords (known) / before',ends(cur,online(lambda i,a:totalPrev*qw/qwPrev+cur['head']-a),rate))
            add('on the way, total x parts (known) / before',ends(cur,online(lambda i,a:totalPrev*len(P)/nPrev+cur['head']-a),rate))
            add('on the way, total x programs (known) / before',ends(cur,online(lambda i,a:totalPrev*pr/prPrev+cur['head']-a),rate))
            # align by the group: the last group's number is the same for the same kind of thing? what was left from the same work on
            where={}
            for i,p in enumerate(prev['parts']): where.setdefault((p['entry'],p['programs'],p['qw']),[]).append(i)
            pos=[0]*(len(P)+1); nxt=0; back=0
            for i,p in enumerate(P):
                w=where.get((p['entry'],p['programs'],p['qw']))
                if w:
                    k=bisect_left(w,nxt)
                    if k<len(w) and w[k]<nxt+200: nxt=w[k]+1
                pos[i+1]=nxt
            add('on the way, what was left after the same part before',ends(cur,online(lambda i,a:tail[pos[i]]),rate))
            cumq=[0]
            for p in P: cumq.append(cumq[-1]+p['qw'])
            ptail=[0]*(len(pe)+1)
            for i in range(len(pe)-1,-1,-1): ptail[i]=ptail[i+1]+prev['parts'][i]['qw']
            add('  same, x quadwords left (known) / left before',ends(cur,online(lambda i,a:tail[pos[i]]*(qw-cumq[i])/max(1,ptail[pos[i]])),rate))
            g=whole[0]/whole[1]
            add('on the way, quadwords left (known) x usual rate',ends(cur,online(lambda i,a:(qw-cumq[i])*g),rate))
        cur['est']=e
        for p in P:
            k=(p['entry'],p['programs'],p['qw']); sig[k]=p['cost'] if k not in sig else (sig[k]*5+p['cost']*3)/8
            r=rates.setdefault(p['entry'],[0.,0.]); r[0]=r[0]*.995+p['cost']; r[1]=r[1]*.995+p['qw']; whole[0]=whole[0]*.9995+p['cost']; whole[1]=whole[1]*.9995+p['qw']
        prev=cur
table('ALL',allR)
