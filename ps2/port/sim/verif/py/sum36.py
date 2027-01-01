# sum36.py log...: images/s in the 3D (v>=40000), split by load, and the budget of an average image
import re,sys,statistics as st
for p in sys.argv[1:]:
    B=[];b=None
    for l in open(p,errors='replace'):
        m=re.search(r'^\s*([\d.]+) \[STAT\] speed ([\d.]+) vblank/s, ([\d.]+) images/s.*per image: (\d+) draws, (\d+) scenes, (\d+) vert',l)
        if m: b=dict(t=float(m[1]),sp=float(m[2]),i=float(m[3]),d=int(m[4]),v=int(m[6]));B.append(b);continue
        if b is None: continue
        m=re.search(r'cores: emu (\d+) %: (.*?) \|',l)
        if m:
            b['emu']=int(m[1])
            for n,x in re.findall(r'([A-Za-z][A-Za-z0-9 ]*?) (\d+)(?= |$)',m[2]): b['e_'+n.strip()]=int(x)
        m=re.search(r'\| gs (\d+) %: idle (\d+)',l)
        if m: b['gs']=100-int(m[2])
        m=re.search(r'first ([\d.]+) ms, second ([\d.]+) ms',l)
        if m and 'two halves' in l: b['h1']=float(m[1]);b['h2']=float(m[2])
    D=[x for x in B if x['v']>=40000]
    print(p,len(B),'blocks,',len(D),'in 3D, last t',B[-1]['t'])
    if not D: continue
    s=sorted(x['i'] for x in D)
    print(' images/s mean %.1f median %.1f min %.1f max %.1f | under 9: %d%% under 11: %d%% over 15: %d%% over 20: %d%%'%(st.mean(s),st.median(s),s[0],s[-1],*(100*sum(c(x) for x in s)/len(s) for c in (lambda x:x<9,lambda x:x<11,lambda x:x>15,lambda x:x>20))))
    print(' speed %.1f'%st.mean(x['sp'] for x in D),'vertices/image %.0f'%st.mean(x['v'] for x in D),'draws %.0f'%st.mean(x['d'] for x in D))
    for lo,hi in((40000,80000),(80000,100000),(100000,120000),(120000,140000),(140000,170000),(170000,999999)):
        q=[x for x in D if lo<=x['v']<hi]
        if q: print('  %6d-%6d v: %3d blocks, %.1f images/s'%(lo,hi,len(q),st.mean(x['i'] for x in q)))
    ks=sorted({k for x in D for k in x if k.startswith('e_')})
    print(' per image ms: total %.1f'%st.mean(1000/x['i'] for x in D),'emu %.1f'%st.mean(x['emu']*10/x['i'] for x in D),'gs %.1f'%st.mean(x['gs']*10/x['i'] for x in D if 'gs' in x),'halves %.1f %.1f'%(st.mean(x['h1'] for x in D if 'h1' in x),st.mean(x['h2'] for x in D if 'h2' in x)),'|',' '.join('%s %.1f'%(k[2:],st.mean(x.get(k,0)*10/x['i'] for x in D)) for k in ks))
