import re,sys
def load(p):
    r=[];cur=None
    for l in open(p,errors='replace'):
        m=re.match(r'\s*([\d.]+) \[STAT\] speed ([\d.]+) vblank/s, ([\d.]+) images/s.*?per image: (\d+) draws, (\d+) scenes, (\d+) vert',l)
        if m:
            cur=dict(t=float(m[1]),vb=float(m[2]),im=float(m[3]),dr=int(m[4]),sc=int(m[5]),v=int(m[6])); r.append(cur); continue
        if cur is None: continue
        m=re.search(r'longest time without a new image: (\d+)',l)
        if m: cur['long']=int(m[1])
        m=re.search(r'cores: emu (\d+) %.*?vif1 (\d+) %.*?gs (\d+) %.*?vif2 (\d+) %',l)
        if m: cur['cores']=tuple(map(int,m.groups()))
        m=re.search(r'first ([\d.]+) ms, second ([\d.]+) ms \(([\d.]+) to go',l)
        if m: cur['h']=tuple(map(float,m.groups()))
        m=re.search(r'apart by ([\d.]+) ms, ([\d.]+) ms to end',l)
        if m: cur['g']=tuple(map(float,m.groups()))
    return r
def avg(x): x=list(x); return sum(x)/len(x) if x else float('nan')
B=[(20,40),(40,60),(60,75),(75,90),(90,110),(110,130),(130,999)]
for p in sys.argv[1:]:
    r=load(p); print(p,len(r),'blocks, end',r[-1]['t'])
    for a,b in B:
        q=[x for x in r if a*1000<=x['v']<b*1000]
        if not q: continue
        h=[x for x in q if 'h' in x]; g=[x for x in q if 'g' in x]; c=[x for x in q if 'cores' in x]
        s=sorted(x['im'] for x in q)
        print(f"  {a:3}-{b:3}k n={len(q):3} images/s {avg(s):5.1f} (min {s[0]:.1f} med {s[len(s)//2]:.1f} max {s[-1]:.1f}) vb {avg(x['vb'] for x in q):.1f} long {avg(x.get('long',0) for x in q):.0f} | halves {avg(x['h'][0] for x in h):.1f} {avg(x['h'][1] for x in h):.1f} scan {avg(x['h'][2] for x in h):.1f} apart {avg(x['g'][0] for x in g):.1f} end {avg(x['g'][1] for x in g):.1f} | emu/vif1/gs/vif2 "+'/'.join(f"{avg(x['cores'][k] for x in c):.0f}" for k in range(4)))
    s=[x for x in r if x['v']>=40000]
    print('  in the 3D: mean',round(avg(x['im'] for x in s),2),'images/s over',len(s)*5,'s; share under 9:',round(100*sum(x['im']<9 for x in s)/len(s)),'%')
