import re,sys,collections
def load(*ps):
    out=[]
    for p in ps:
        cur=None
        for l in open(p,errors='replace'):
            m=re.search(r'speed ([\d.]+) vblank/s, ([\d.]+) images/s, EE ([\d.]+) M/s \| per image: (\d+) draws, (\d+) scenes, (\d+) vertices.*pc (\w+)',l)
            if m: cur=dict(vb=float(m[1]),im=float(m[2]),ee=float(m[3]),draws=int(m[4]),scenes=int(m[5]),vx=int(m[6]),pc=m[7],t=float(l.split()[0])); out.append(cur); continue
            if not cur: continue
            m=re.search(r'cores: (.*)',l)
            if m:
                for part in m[1].split(' | '):
                    n=re.match(r'(\w+) (\d+) %:(.*)',part)
                    if not n: continue
                    cur[n[1]]=int(n[2])
                    for k,v in re.findall(r'([A-Za-z][A-Za-z0-9 ]*?) (\d+)(?= |$)',n[3].strip()): cur[n[1]+'_'+k.strip()]=int(v)
            m=re.search(r'without a flip \(\+ ([\d.]+) with nothing new\) \| waits: late ([\d.]+) %.*?vblank ([\d.]+) %.*?register ([\d.]+) %.*?other ([\d.]+) %',l)
            if m: cur['empty']=float(m[1]); cur['late']=float(m[2]); cur['wvb']=float(m[3]); cur['wreg']=float(m[4]); cur['woth']=float(m[5])
    return out
runs=eval(sys.argv[1])
R={}
for n,ps in runs:
    r=R[n]=load(*ps); q=[x for x in r if x['vx']>30000 and x['im']>0 and x['t']<590]
    f=lambda k:sum(x.get(k,0) for x in q)/len(q)
    print('%s n=%d im %.2f vb %.1f ee %.1f M/s draws %.0f scenes %.1f vx %.0f | emu %.0f vif1 %.0f vif2 %.0f gs %.0f spu %.0f | empty %.1f/s'%((n,len(q))+tuple(f(k) for k in('im','vb','ee','draws','scenes','vx','emu','vif1','vif2','gs','spu','empty'))))
    for t in('emu','gs'):
        # zones are shares of all the time looked at (idle and waits included)
        ks=sorted({k for x in q for k in x if k.startswith(t+'_')})
        print('   %s ms per image: '%t+' '.join('%s %.1f'%(k[len(t)+1:],sum(1000*x.get(k,0)/100/x['im'] for x in q)/len(q)) for k in ks))
    print('   M EE per image %.2f, period %.0f ms'%(sum(x['ee']/x['im'] for x in q)/len(q),sum(1000/x['im'] for x in q)/len(q)))
ns=[n for n,_ in runs]
for i in range(len(ns)-1):
    A,B=R[ns[i]],R[ns[-1]]; s=[]
    for b in B:
        if b['vx']<30000 or b['im']<=0: continue
        n=[a for a in A if a['im']>0 and abs(a['vx']-b['vx'])<9000 and abs(a['draws']-b['draws'])<120]
        if n: s.append((b['im'],sum(a['im'] for a in n)/len(n),b['vb'],sum(a['vb'] for a in n)/len(n)))
    if s: print('matched',len(s),ns[-1],'%.2f images/s against %.2f (%s); vblank/s %.1f against %.1f'%(sum(x[0] for x in s)/len(s),sum(x[1] for x in s)/len(s),ns[i],sum(x[2] for x in s)/len(s),sum(x[3] for x in s)/len(s)))
