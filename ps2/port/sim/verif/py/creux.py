# creux.py <log> <from> <to> [n]: the slowest 5 s of a stretch, what is saturated, and ms per image of each VU1 program over the slow half
import re,sys
f,lo,hi=sys.argv[1],float(sys.argv[2]),float(sys.argv[3]);n=int(sys.argv[4]) if len(sys.argv)>4 else 8
R={}
for l in open(f,errors='replace'):
    m=re.match(r'\s*([\d.]+) \[(STAT|PARTS|GAME)\] (.*)',l)
    if not m or not lo<=float(m[1])<=hi: continue
    r=R.setdefault(round(float(m[1])),{});q=m[3]
    if q.startswith('speed'):
        x=re.match(r'speed ([\d.]+) vblank/s, ([\d.]+) images/s.*?: (\d+) draws, (\d+) scenes, (\d+) vertices, (\d+) conv',q)
        if x: r['s']=[float(v) for v in x.groups()]
    elif q.startswith('cores'): r['c']=q
    elif q.startswith('vu1 programs'): r['p']={}; [r['p'].__setitem__(a,(r['p'].get(a,(0,0))[0]+float(b),r['p'].get(a,(0,0))[1]+int(c))) for a,b,c in re.findall(r'(\w+) ([\d.]+) % \((\d+)/s',q)]; r['pt']=float(re.search(r'vu1 programs: ([\d.]+)',q)[1])
    elif q.startswith('vu1 packets'): r['k']={a:int(b) for a,b in re.findall(r'(auto_\w+|\b[0-9a-f]{4}\b) (\d+)/s',q)}
    elif q.startswith('two halves'): r['h']=re.search(r'first ([\d.]+) ms, second ([\d.]+) ms.*longest part ([\d.]+)',q).groups()
W=sorted((t for t in R if 's' in R[t] and 'c' in R[t] and 'p' in R[t]),key=lambda t:R[t]['s'][1])
for t in W[:n]:
    r=R[t];c=r['c'];g=lambda p:(re.search(p,c) or [0,'0'])[1]
    print('%5d s %4.1f im/s speed %4.1f draws %4d scenes %2d vert %6d | emu %s vif1 %s vif2 %s gpu-wait %s | halves %s | 21b8 %.0f 18c0 %.0f pk/im'%(t,r['s'][1],r['s'][0],r['s'][2],r['s'][3],r['s'][4],g(r'EE (\d+)'),g(r'vif1 (\d+)'),g(r'vif2 (\d+)'),g(r'present (\d+)'),'/'.join(r.get('h',('?',))),sum(v for k,v in r.get('k',{}).items() if '21b8' in k)/r['s'][1],sum(v for k,v in r.get('k',{}).items() if '18c0' in k)/r['s'][1]))
H=W[:max(3,len(W)//2)];d={}
for t in H:
    for a,(b,c) in R[t]['p'].items(): x=d.setdefault(a,[0,0]);x[0]+=b*10/R[t]['s'][1];x[1]+=c/R[t]['s'][1]
print('slow half (%d x 5 s), VU1 ms per image: total %.1f |'%(len(H),sum(R[t]['pt']*10/R[t]['s'][1] for t in H)/len(H)),', '.join('%s %.1f (x%.0f)'%(a.replace('auto_','')[:9],b/len(H),c/len(H)) for a,(b,c) in sorted(d.items(),key=lambda i:-i[1][0])[:9]))
w=dict(vif=0,gpu=0,emu=0)
for t in W:
    c=R[t]['c'];g=lambda p:int((re.search(p,c) or [0,'0'])[1])
    w['gpu' if g(r'present (\d+)')>30 else 'vif' if g(r'vif1 (\d+)')>=93 else 'emu']+=1
print('what limits, %% of the time: geometry %d, GPU %d, main core or nothing %d'%tuple(100*w[k]/len(W) for k in('vif','gpu','emu')))
