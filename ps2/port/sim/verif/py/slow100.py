# slow100.py <log.txt> : slow images by the thread that was the longest, and what it did
import sys,re,collections
t=open(sys.argv[1],errors='replace').read(); G=collections.defaultdict(list); game={}
last=None
for l in t.split('\n'):
    m=re.search(r'\[SLOW\] (\d+) ms[^:]*: (.*?) \| (\d+) vertices, (\d+) draws, (\d+) textures \((\d+) KB\), (\d+) models made.*?(\d+) blocks compiled, (\d+) KB',l)
    if m:
        th={}
        for part in ('| '+m[2]).split('|')[1:]:
            w=part.split(); th[w[0]]=(int(w[1]),' '.join(w[2:]))
        big=max(th,key=lambda k:th[k][0]-(0 if k!='gs' else sum(int(x) for x in re.findall(r'idle (\d+)',th[k][1])))); last=(int(m[1]),th,dict(draws=int(m[4]),models=int(m[7]),compiled=int(m[8]),disc=int(m[9])),l.split()[0]); G[big].append(last)
    elif '[SLOW] game' in l and last: game[last[3]]=l.split('samples:')[1].split()[::2][:26]
for k,v in sorted(G.items(),key=lambda x:-len(x[1])):
    print('%s the longest: %d images, mean %.0f ms'%(k,len(v),sum(x[0] for x in v)/len(v)))
    for x in sorted(v,key=lambda x:-x[0])[:9]: print('   t=%s %d ms | '%(x[3],x[0])+' | '.join('%s %d %s'%(n,a,b) for n,(a,b) in x[1].items())+' | %s'%x[2])
