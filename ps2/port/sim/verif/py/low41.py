import re,sys
for f in sys.argv[1:]:
    B=[];cur=None
    for l in open(f,errors='replace'):
        m=re.search(r'^\s*([\d.]+) \[STAT\] speed ([\d.]+) vblank/s, ([\d.]+) images/s.*?(\d+) vertices',l)
        if m: cur=[float(m[1]),float(m[3]),int(m[4]),None]; B.append(cur)
        m=re.search(r'longest time without a new image: (\d+) ms',l)
        if m and cur: cur[3]=int(m[1])
    G=[b for b in B if b[2]>=40000 and b[3]]
    n=sum(b[1]*5.17 for b in G); k=round(n/100)
    L=sorted((b[3] for b in G),reverse=True)
    top=L[:min(k,len(L))]
    print(f,'blocks',len(G),'images',round(n),'1% =',k,'| mean of the',len(top),'worst waits',round(sum(top)/len(top),1),'ms ->',round(1000*len(top)/sum(top),1),'fps | percentile bound',top[-1],'ms ->',round(1000/top[-1],1))
    print('  waits: max',L[:8],'median',L[len(L)//2],'min',L[-1],' over 200:',sum(x>200 for x in L),'over 150:',sum(x>150 for x in L))
    r=sorted(b[1] for b in G); print('  worst 5 s blocks',r[:6],'median',r[len(r)//2],'mean',round(sum(r)/len(r),1))
    for b in sorted(G,key=lambda b:-b[3])[:4]: print('    at',b[0],'images/s',b[1],'vertices',b[2],'wait',b[3])
