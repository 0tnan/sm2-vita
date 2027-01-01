# emul106.py <listes.bin>... : the cut chosen by CListWalk, for lists with blocks that were never seen: the place by its number or by its
# block, and what a new block is foreseen to take (age: how many times it was seen). The end of a list as tail99.py finds it
import sys
from walk97 import load,pct
A0,B0=1850,900
def run(L,mode,FACTOR=(1,),STEPS=(.3,),caution=0,skip=20,rows=None):
    us={}; fl={}; age={}; q=.5; prev=None; old=None; out=[]
    F=lambda a:FACTOR[min(a,len(FACTOR)-1)]; ST=lambda a:STEPS[min(a,len(STEPS)-1)]
    for n,cur in enumerate(L):
        if not cur['twin']: continue
        P=cur['parts']; B=cur['blocks']; raw=[(0 if b[1]&0x10000 else b[0],b[1]&0xFFFF) for b in B]; keys=[k if k[0] else (0,k[1],raw[i-1] if i else 0) for i,k in enumerate(raw)]
        get=lambda k:us.get(k,k[1]*q+1)*F(age.get(k,0)); at=P[cur['twin']]['tags']; c=[p['cost'] for p in P]; cum=[cur['head']]
        for x in c: cum.append(cum[-1]+x)
        real=lambda T:(cum[T]+A0,max(1000,cur['scan']+8.9*((P[T]['tags'] if T<len(P) else len(B))-at))+cum[-1]-cum[T]+B0)
        new=sum(k not in us for k in keys)
        if n>skip:
            allus=sum(get(k) for k in keys); g=o=cnt=0; before=0; b=1e18; res=None; whole=False; doubt=False
            for i,k in enumerate(keys):
                f=fl.get(k,(0,0,0))
                if f[0]: g+=1; o=0; whole=f[2]; doubt=False
                elif k not in us and k[1]: doubt=True
                ob=f[1] if g else 0
                if (f[0] or ob) and not whole and cnt:
                    first=before+950; second=allus-before+old*cnt+(caution if doubt else 0)
                    if max(first,second)<b: b=max(first,second); res=(g,o if f[0] else o+1,first,second,i)
                o+=ob; cnt+=f[0]+ob; before+=get(k)
            T=len(P)
            for j,p in enumerate(P):
                if (mode=='index' and (p['place']>>16,p['place']&0xFFFF)>=res[:2]) or (mode=='tags' and p['tags']-1>=res[4]): T=j; break
            f,s=real(T); perfect=min(max(real(t)) for t in range(1,len(P)))
            out.append((max(f,s),perfect,f,s,res[2],res[3],new,T<len(P) and P[T]['whole']))
        t=[p['tags']-1 for p in P]+[len(B)]; acc={}
        def learn(a,z,c,f):
            if a>=z: return
            s=sum(get(k) for k in keys[a:z])
            for k in keys[a:z]: x=acc.setdefault(k,[0,0]); x[0]+=get(k)*(max(c,1)/s); x[1]+=1; fl[k]=(0,0,0)
            fl[keys[a]]=f
        learn(0,t[0],cur['head'],(0,0,0)); i=0
        while i<len(P):
            j=i+1
            while j<len(P) and t[j]==t[i]: j+=1
            isg=(P[i]['place']&0xFFFF)==0; learn(t[i],t[j] if j<len(P) else len(B),sum(c[i:j]),(isg,j-i-isg,P[i]['whole'])); i=j
        for k,x in acc.items():
            a=age.get(k,0); base=us.get(k,k[1]*q+1); us[k]=max(.3,base+ST(a)*(x[0]/x[1]/F(a)-base)); age[k]=a+1
        q+=(cum[-1]/sum(k[1] for k in keys)-q)*.1; old=cur['scan']/cur['twin']
    return out
def show(name,A,cond=lambda r:1):
    R=[r for r in A if cond(r)]
    if not R: return
    m=lambda i:sum(r[i] for r in R)/len(R)/1000
    v=[r[0] for r in R]; print('%-44s %5d lists: mean %.2f (perfect %.2f) 90 %% %.1f 95 %% %.1f 99 %% %.1f | first %.1f second %.1f, foreseen %.1f %.1f | in a whole group %d'%(name,len(R),m(0),m(1),pct(v,.9),pct(v,.95),pct(v,.99),m(2),m(3),m(4),m(5),sum(1 for r in R if r[7])))
WAYS=(('0.46','index'),('by the block','tags'),('and the ages','tags',(2.1,2.7,1.4,1.2,1.0),(.6,.5,.4,.3)),('and doubt 3 ms','tags',(2.1,2.7,1.4,1.2,1.0),(.6,.5,.4,.3),3000))
if __name__=='__main__':
    Ls=[load(p) for p in sys.argv[1:]]
    for w in WAYS:
        A=[r for L in Ls for r in run(L,*w[1:])]
        show(w[0],A); show('   40 new blocks or more',A,lambda r:r[6]>=40)
