# lieux.py <log>: a player's session, by place: images/s, speed, what is saturated, and the program of the particles
import re,sys
R={}
def put(t,k,v): R.setdefault(round(t),{})[k]=v
for l in open(sys.argv[1],errors='replace'):
    m=re.match(r'\s*([\d.]+) \[(STAT|CITY)\] (.*)',l)
    if not m: continue
    t=float(m[1]);r=m[3]
    if m[2]=='CITY':
        x=re.search(r'closed place (\w+)',r); put(t,'place',x[1] if x else 'city'); continue
    if r.startswith('speed'):
        x=re.match(r'speed ([\d.]+) vblank/s, ([\d.]+) images/s.*?: (\d+) draws, (\d+) scenes, (\d+) vertices',r)
        if x: put(t,'s',tuple(float(v) for v in x.groups()))
    elif r.startswith('cores'):
        e=re.search(r'emu (\d+) %',r);a=re.search(r'vif1 (\d+) %',r);b=re.search(r'vif2 (\d+) %',r);p=re.search(r'present (\d+)',r);w=re.search(r'wait time (\d+)',r);ee=re.search(r'EE (\d+)',r)
        put(t,'c',tuple(int(x[1]) if x else 0 for x in(e,a,b,p,w,ee)))
    elif r.startswith('vu1 packets'):
        for q in ('21b8','18c0'):
            x=re.search(r'auto_%s\w+ (\d+)/s'%q,r)
            if x: put(t,q,int(x[1]))
runs=[]
for t in sorted(R):
    r=R[t]
    if 's' not in r or 'c' not in r: continue
    p=r.get('place','?')
    if not runs or runs[-1][0]!=p or t-runs[-1][1][-1][0]>12: runs.append([p,[]])
    runs[-1][1].append((t,r))
for p,q in runs:
    if len(q)<2: continue
    n=len(q);s=[x[1]['s'] for x in q];c=[x[1]['c'] for x in q];av=lambda v:sum(v)/n
    im=sorted(x[1] for x in s)
    print('%5d-%-5d %-7s %4.1f images/s (worst 5 s %4.1f, slowed %3.0f %% of the time) draws %4.0f vert %6.0f | emu %3.0f EE %3.0f vif1 %3.0f vif2 %3.0f gpu-wait %3.0f | particles %3.0f %%'%(q[0][0],q[-1][0],p,av([x[1] for x in s]),im[0],100*av([x[0]<48.5 for x in s]),av([x[2] for x in s]),av([x[4] for x in s]),av([x[0] for x in c]),av([x[5] for x in c]),av([x[1] for x in c]),av([x[2] for x in c]),av([x[3] for x in c]),100*av(['21b8' in x[1] or '18c0' in x[1] for x in q])))
