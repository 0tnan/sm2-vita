import re,sys
def load(p):
    out=[];cur=None
    for l in open(p,errors='replace'):
        m=re.search(r'speed ([\d.]+) vblank/s, ([\d.]+) images/s, EE ([\d.]+) M/s \| per image: (\d+) draws, (\d+) scenes, (\d+) vertices',l)
        if m: cur=dict(t=float(l.split()[0]),vb=float(m[1]),im=float(m[2]),ee=float(m[3]),draws=int(m[4]),vx=int(m[6])); out.append(cur); continue
        if not cur: continue
        m=re.search(r'cores: emu (\d+) %:(.*?)\| vif1 (\d+) %(.*)',l)
        if m:
            cur['emu']=int(m[1]);cur['emud']=m[2];cur['vif1']=int(m[3]);cur['rest']=m[4]
            for k in('gs','vif2'):
                n=re.search(k+r' (\d+) %:?([^|]*)',m[4]); cur[k]=int(n[1]) if n else 0; cur[k+'d']=n[2] if n else ''
        m=re.search(r'two halves: ([\d.]+) lists/s \((\d+) wrong starts\), first ([\d.]+) ms, second ([\d.]+) ms \(([\d.]+)',l)
        if m: cur['h']=tuple(float(x) for x in m.groups())
        m=re.search(r'taken back (\d+)',l)
        if m: cur['back']=int(m[1])
    return out
a=load(sys.argv[1]);b=load(sys.argv[2])
for name,r in((sys.argv[1],a),(sys.argv[2],b)):
    print(name)
    for lo,hi in((20000,60000),(60000,75000),(75000,90000),(90000,110000),(110000,999999)):
        q=[x for x in r if lo<=x['vx']<hi and x['im']>0 and x['im']<20]
        if q:
            f=lambda k:sum(x.get(k,0) for x in q)/len(q)
            print('%6d-%6d n=%2d vx %6.0f  images/s %.1f  vblank/s %.1f  EE %.1f M/s draws %.0f | emu %.0f vif1 %.0f vif2 %.0f gs %.0f'%(lo,hi,len(q),f('vx'),f('im'),f('vb'),f('ee'),f('draws'),f('emu'),f('vif1'),f('vif2'),f('gs')))
h=[x['h'] for x in b if 'h' in x]; print('halves',len(h),'wrong',sum(x[1] for x in h),'first %.1f second %.1f scan %.1f'%tuple(sum(x[i] for x in h)/len(h) for i in(2,3,4)),'max back',max(x.get('back',0) for x in b))
for x in b[-12:]: print(x['t'],x['vb'],x['im'],x['vx'],'emu',x.get('emu'),x.get('emud','')[:90],'| vif1',x.get('vif1'),x.get('rest','')[:170],x.get('h'))
