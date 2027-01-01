# walk97.py <listes.bin>... : the cut from a walk through the DMA tags of the new list; what each block takes is learned from one list to the next
import sys,struct
def load(path):
    d=open(path,'rb').read(); w=struct.unpack('<%dI'%(len(d)//4),d); i=0; L=[]
    while i+13<len(w):
        assert w[i]==0x5453494D,i
        n=w[i+1]; h=dict(zip('head twin first scan firstEnd twinEnd partEnd exp0 exp1 total'.split(),w[i+2:i+12])); i+=12
        h['parts']=[dict(place=x[0],cost=x[1],qw=x[2]&0x7FFFFFFF,whole=x[2]>>31,first=x[3],programs=x[4]&0xFFFF,entry=x[4]>>16,tags=x[5]) for x in (w[i+k*6:i+k*6+6] for k in range(n))]; i+=n*6
        m=w[i]; i+=1; h['blocks']=[(w[i+k*2],w[i+k*2+1]) for k in range(m)]; i+=m*2; L.append(h)
    return L
def ends(cur,T,rate,extra=0):
    c=[p['cost'] for p in cur['parts']]; return max(cur['head']+sum(c[:T]),extra+rate*T+sum(c[T:]))
def best(cost,head,parts,rate,extra=0):
    total=head+sum(cost); first=head; b=None; at=0
    for i in range(1,len(cost)):
        first+=cost[i-1]
        if parts[i]['whole']: continue
        l=max(first,extra+rate*i+total-first)
        if b is None or l<b: b=l; at=i
    return at
def pct(v,q): v=sorted(v); return v[min(len(v)-1,int(q*len(v)))]/1000
def table(name,R):
    print(name)
    for n,v in R.items(): print('   %-52s mean %5.1f  half %5.1f  90 %% %5.1f  95 %% %5.1f  99 %% %5.1f'%(n,sum(v)/len(v)/1000,*(pct(v,q) for q in(.5,.9,.95,.99))))
if __name__=='__main__':
    ALL={}
    for path in sys.argv[1:]:
        L=load(path); R={}
        from sched75 import keep,choose,index
        print(path.split('/')[-2],len(L),'lists; blocks a list: %d; parts %d; tags in order: %s; last part starts at tag %.3f of the blocks'%(sum(len(l['blocks']) for l in L)/len(L),sum(len(l['parts']) for l in L)/len(L),all(a['tags']<=b['tags'] for l in L for a,b in zip(l['parts'],l['parts'][1:])),sum(l['parts'][-1]['tags']/max(1,len(l['blocks'])) for l in L)/len(L)))
        for alpha,keyed in((.5,'address'),(.3,'address'),(.5,'size')):
            est={}; rate_=[2000.,2000.]; prev=None; name='walk, blocks known by %s, step %.1f'%(keyed,alpha); err=[]
            for n,cur in enumerate(L):
                P=cur['parts']; B=cur['blocks']; g=rate_[0]/rate_[1]
                if prev is None or 'kept' not in cur: cur['kept']=keep(prev,cur)
                scan=cur['scan']/max(1,cur['twin'])
                key=(lambda b:(b[1],b[0] if not b[1]&0x10000 else 0)) if keyed=='address' else (lambda b:b[1])
                keys=[key(b) for b in B]; e=[est.get(k) for k in keys]; e=[(k[0] if keyed=='address' else k)%0x10000*g+1 if x is None else x for k,x in zip(keys,e)]
                # of each part: its blocks
                t=[p['tags']-1 for p in P]+[len(B)]; part=[]
                for i in range(len(P)): part.append(sum(e[t[i]:t[i+1]]) if t[i+1]>t[i] else 0)
                if prev and n>20:
                    add=lambda nm,x:(R.setdefault(nm,[]).append(x),ALL.setdefault(nm,[]).append(x))
                    if alpha==.5 and keyed=='address':
                        at=choose(prev,0,scan); add('now',ends(cur,index(cur,prev['parts'][at]['place']) if at else len(P),scan)); add('perfect',ends(cur,best([p['cost'] for p in P],cur['head'],P,scan),scan))
                    for extra in((0,1000) if alpha==.5 and keyed=='address' else (0,)): add(name+(' (walk of 1 ms)' if extra else ''),ends(cur,best(part,cur['head'],P,scan,extra),scan,extra))
                    err.append(abs(sum(part)/sum(p['cost'] for p in P)-1))
                # learn: the error of a part goes to its blocks, in proportion
                i=0
                while i<len(P):
                    j=i+1
                    while j<len(P) and t[j]==t[i]: j+=1
                    if t[j]>t[i]:
                        c=sum(p['cost'] for p in P[i:j]); s=sum(e[t[i]:t[j]]); f=1+alpha*(max(c,1)/s-1)
                        for k in range(t[i],t[j]): est[keys[k]]=max(.3,e[k]*f)
                    i=j
                rate_[0]=rate_[0]*.9+sum(p['cost'] for p in P)*.1; rate_[1]=rate_[1]*.9+sum(b[1]&0xFFFF for b in B)*.1; prev=cur
            print('   %s: error of the total %.1f %%'%(name,100*sum(err)/len(err)))
        table(path.split('/')[-2],R)
    table('ALL',ALL)
