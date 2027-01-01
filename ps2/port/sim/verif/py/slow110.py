# slow110.py <log.txt>... : the slow images ([SLOW] lines), by the stage that was the longest and what the main thread waited for
import sys,re,collections
for p in sys.argv[1:]:
    t=open(p,errors='replace').read(); G=collections.defaultdict(list)
    for l in re.findall(r'\[SLOW\] (\d+ ms.*)',t):
        ms=int(l.split()[0]); part={}
        for s in l.split('|'):
            m=re.match(r'\s*(?:\d+ ms[^:]*:\s*)?(emu|vif1|vif2|gs|gpu)\s+(\d+)(.*)',s)
            if m: part[m[1]]=(int(m[2]),dict((a,int(b)) for a,b in re.findall(r'([\w-]+) (\d+)',m[3])))
        if not part: continue
        w=max(part,key=lambda k:part[k][0]); e=part['emu'][1]; big=[k for k,v in e.items() if k!='EE' and v>=12]
        c=int((re.search(r'(\d+) blocks compiled',l) or [0,0])[1]); key=w+(' (with '+','.join(sorted(big))+')' if big and part[w][0]<ms*.8 else '')+(' compiled' if c else '')
        G[key].append((ms,l))
    print(p.split('/')[-2],sum(map(len,G.values())),'slow images described')
    for k,v in sorted(G.items(),key=lambda x:-len(x[1])): print('  %3d  %-40s mean %.0f ms | %s'%(len(v),k,sum(a for a,_ in v)/len(v),v[len(v)//2][1][:300]))
