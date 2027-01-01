# emul98.py <listes.bin>... : ListWalk.h and ChooseWalkPlace as they are written, on recorded lists: what they expect and what it would have been
import sys
from walk97 import load,ends,best,pct
from sched75 import keep,choose,index
def run(L,mode='mul',STEP=.3,ctx=0,obj=True):
    us={}; fl={}; q=.5; scanCost=0; R={k:[] for k in('now','perfect','walk','expF','expS','gotF','gotS','obj','miss')}; prev=None
    for n,cur in enumerate(L):
        P=cur['parts']; B=cur['blocks']
        if prev is None or 'kept' not in cur: cur['kept']=keep(prev,cur)
        keys=[(0 if b[1]&0x10000 else b[0],b[1]&0xFFFF) for b in B]
        if ctx: keys=[k if k[0] else (0,k[1])+tuple(keys[i+d] if 0<=i+d<len(keys) else 0 for d in ((1,) if ctx==1 else (-1,) if ctx==2 else (-1,1))) for i,k in enumerate(keys)]
        get=lambda k:us.get(k,k[1]*q+1)
        scan=cur['scan']/max(1,cur['twin'])
        if n>20:
            allus=sum(get(k) for k in keys); g=o=cnt=0; before=0; b=allus*.875; res=None; whole=False
            for i,k in enumerate(keys):
                f=fl.get(k,(0,0,0))
                if f[0]: g+=1; o=0; whole=f[2]
                ob=f[1] if g else 0
                if (f[0] or (ob and obj)) and not whole and cnt:
                    first=before; second=allus-before+scanCost*cnt
                    if max(first,second)<b: b=max(first,second); res=(g,o if f[0] else o+1,first,second,i)
                o+=ob; cnt+=f[0]+ob; before+=get(k)
            T=len(P)
            if res:
                for j,p in enumerate(P):
                    if (p['place']>>16,p['place']&0xFFFF)>=res[:2]: T=j; break
                c=[p['cost'] for p in P]; R['expF'].append(res[2]); R['expS'].append(res[3]); R['gotF'].append(cur['head']+sum(c[:T])); R['gotS'].append(scan*T+sum(c[T:])); R['obj'].append(res[1]!=0)
                R['miss'].append(abs((P[T]['tags']-1 if T<len(P) else len(B))-res[4]))
            R['walk'].append(ends(cur,T,scan)); at=choose(prev,0,scan); R['now'].append(ends(cur,index(cur,prev['parts'][at]['place']) if at else len(P),scan)); R['perfect'].append(ends(cur,best([p['cost'] for p in P],cur['head'],P,scan),scan))
        t=[p['tags']-1 for p in P]+[len(B)]
        def learn(a,z,c,f):
            if a>=z: return
            s=sum(get(k) for k in keys[a:z]); fac=1+STEP*(max(c,1)/s-1)
            if mode=='mul':
                for k in keys[a:z]: us[k]=max(.3,get(k)*fac); fl[k]=(0,0,0)
            else:
                for k in keys[a:z]: x=acc.setdefault(k,[0,0]); x[0]+=get(k)*(max(c,1)/s); x[1]+=1; fl[k]=(0,0,0)
            fl[keys[a]]=f
        acc={}
        learn(0,t[0],cur['head'],(0,0,0)); i=0
        while i<len(P):
            j=i+1
            while j<len(P) and t[j]==t[i]: j+=1
            isg=(P[i]['place']&0xFFFF)==0; learn(t[i],t[j] if j<len(P) else len(B),sum(p['cost'] for p in P[i:j]),(isg,j-i-isg,P[i]['whole'])); i=j
        for k,x in acc.items(): e=get(k); us[k]=max(.3,e+STEP*(x[0]/x[1]-e)) if k in us or mode=='avg' else x[0]/x[1]
        qw=sum(k[1] for k in keys); q+=((cur['head']+sum(p['cost'] for p in P))/qw-q)*.1; scanCost=scan; prev=cur
    return R
if __name__=='__main__':
    Ls=[load(p) for p in sys.argv[1:]]
    for name,o in (('as in g98',{}),('mean, .3',dict(mode='avg')),('first time as it is, .3',dict(mode='new')),('  .5',dict(mode='new',STEP=.5)),('  next block too',dict(mode='new',ctx=1)),('  block before too',dict(mode='new',ctx=2)),('  both',dict(mode='new',ctx=3)),('  both, .5',dict(mode='new',ctx=3,STEP=.5)),('  both, groups only',dict(mode='new',ctx=3,obj=False))):
        A={}
        for L in Ls:
            for k,v in run(L,**o).items(): A.setdefault(k,[]).extend(v)
        m=lambda k:sum(A[k])/len(A[k])
        if name=='as in g98':
            for k in('now','perfect'): print('%-26s mean %.1f 90 %% %.1f 95 %% %.1f 99 %% %.1f'%(k,m(k)/1000,pct(A[k],.9),pct(A[k],.95),pct(A[k],.99)))
        k='walk'; print('%-26s mean %.1f 90 %% %.1f 95 %% %.1f 99 %% %.1f | expected %.1f %.1f, would be %.1f %.1f | at an object %.0f %%, %.1f blocks away'%(name,m(k)/1000,pct(A[k],.9),pct(A[k],.95),pct(A[k],.99),m('expF')/1000,m('expS')/1000,m('gotF')/1000,m('gotS')/1000,100*m('obj'),m('miss')))
