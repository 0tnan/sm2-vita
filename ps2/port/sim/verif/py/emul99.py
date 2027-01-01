# emul99.py <listes.bin>... : ListWalk.h as it is in g99, with the end of a list as tail99.py finds it: max(first + 1.85, second + 0.9)
import sys
from walk97 import load,pct
A0,B0=1850,900
def run(L,skew,scanmode,STEP=.3):
    us={}; fl={}; q=.5; R={k:[] for k in('perfect','walk','F','S','eF','eS')}; prev=None; rate=9.; const=2000.; old=None; passc=2500
    for n,cur in enumerate(L):
        if not cur['twin']: continue
        P=cur['parts']; B=cur['blocks']; raw=[(0 if b[1]&0x10000 else b[0],b[1]&0xFFFF) for b in B]; keys=[k if k[0] else (0,k[1],raw[i-1] if i else 0) for i,k in enumerate(raw)]
        get=lambda k:us.get(k,k[1]*q+1); at=cur['parts'][cur['twin']]['tags']; c=[p['cost'] for p in P]; cum=[cur['head']]
        for x in c: cum.append(cum[-1]+x)
        real=lambda T:(cum[T]+A0,max(1000,cur['scan']+8.9*((P[T]['tags'] if T<len(P) else len(B))-at))+cum[-1]-cum[T]+B0)
        if n>20:
            allus=sum(get(k) for k in keys); g=o=cnt=0; before=0; b=1e9; res=None; whole=False
            for i,k in enumerate(keys):
                f=fl.get(k,(0,0,0))
                if f[0]: g+=1; o=0; whole=f[2]
                ob=f[1] if g else 0
                if (f[0] or ob) and not whole and cnt:
                    scan=old*cnt if scanmode=='parts' else const+rate*i
                    first=before+(passc if skew is None else skew); second=allus-before+scan
                    if max(first,second)<b: b=max(first,second); res=(g,o if f[0] else o+1,first,second)
                o+=ob; cnt+=f[0]+ob; before+=get(k)
            T=len(P)
            for j,p in enumerate(P):
                if (p['place']>>16,p['place']&0xFFFF)>=res[:2]: T=j; break
            f,s=real(T); R['F'].append(f); R['S'].append(s); R['eF'].append(res[2]); R['eS'].append(res[3]); R['walk'].append(max(f,s)); R['perfect'].append(min(max(real(t)) for t in range(1,len(P))))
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
        for k,x in acc.items(): e=get(k); us[k]=max(.3,e+STEP*(x[0]/x[1]-e))
        q+=(cum[-1]/sum(k[1] for k in keys)-q)*.1; old=cur['scan']/cur['twin']; r=(cur['scan']-const)/at; rate+=(r-rate)*.1
    return R
if __name__=='__main__':
    Ls=[load(p) for p in sys.argv[1:]]
    for name,a in (('as g99',(None,'parts')),('1 ms between the ends',(950,'parts')),('and the way from the blocks',(950,'blocks')),('  0 ms',(0,'blocks')),('  0.5 ms',(500,'blocks')),('  1.5 ms',(1500,'blocks'))):
        A={}
        for L in Ls:
            for k,v in run(L,*a).items(): A.setdefault(k,[]).extend(v)
        m=lambda k:sum(A[k])/len(A[k])/1000
        if a[0] is None: print('%-30s mean %.2f 90 %% %.1f 95 %% %.1f 99 %% %.1f'%('perfect',m('perfect'),pct(A['perfect'],.9),pct(A['perfect'],.95),pct(A['perfect'],.99)))
        print('%-30s mean %.2f 90 %% %.1f 95 %% %.1f 99 %% %.1f | first %.1f second %.1f | expected %.1f %.1f'%(name,m('walk'),pct(A['walk'],.9),pct(A['walk'],.95),pct(A['walk'],.99),m('F'),m('S'),m('eF'),m('eS')))
