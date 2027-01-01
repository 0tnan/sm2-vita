# two40.py old/prof.txt new/prof.txt : cycles per vblank of the geometry and GS threads, and what changed
import re,sys
def load(f):
    th={}; cur=None
    for l in open(f,errors='replace'):
        m=re.match(r'thread (\w+): .*~([\d.]+) M cycles',l)
        if m: cur=m[1]; th[cur]=[float(m[2]),{}]; continue
        m=re.match(r'\s+([\d.]+) %\s+([\d.]+) M\s+\(memory ([\d.]+)\)\s+(.*)',l)
        if m and cur: th[cur][1][m[4].strip()[:70]]=float(m[2])
    return th
def split(t):
    geo=[v for v in t.values() if any('CVif' in f for f in v[1])]; gs=[v for v in t.values() if any('SubmitWriteBufferImpl' in f for f in v[1])]; out=[]
    for g in (geo,gs):
        s={}
        for v in g:
            for f,c in v[1].items(): s[f]=s.get(f,0)+c
        out.append((sum(v[0] for v in g),s))
    return out
a,b=split(load(sys.argv[1])),split(load(sys.argv[2]))
for n,x,y in zip(('geometry','drawing'),a,b):
    print('%s: %.2f -> %.2f M cycles (%+.1f %%)'%(n,x[0],y[0],100*(y[0]/x[0]-1)))
    for f in sorted(set(x[1])|set(y[1]),key=lambda f:-abs(x[1].get(f,0)-y[1].get(f,0)))[:14]: print('   %6.3f -> %6.3f  %s'%(x[1].get(f,0),y[1].get(f,0),f))
