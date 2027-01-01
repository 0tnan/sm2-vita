# monde.py <log>... : how much of a run was really in the busy city
import re,sys
for f in sys.argv[1:]:
    t=open(f,errors='replace').read()
    c=[(float(a),int(b),int(p)) for a,b,p in re.findall(r'^\s*([\d.]+) \[CITY\] (\d+) cars.*?, (\d+) people',t,re.M)]
    s=[(float(a),float(v),float(i),int(d)) for a,v,i,d in re.findall(r'^\s*([\d.]+) \[STAT\] speed ([\d.]+) vblank/s, ([\d.]+) images/s.*?: (\d+) draws',t,re.M)]
    T=re.findall(r'\[TOUR\] (.*)',t); q=[int(x) for x in re.findall(r'for (\d+) KB asked',t)]
    n=max(1,len(c)); print(f.split('/')[-2])
    print('  %d readings: nobody and no car %.0f %%, cars %.1f and people %.1f on average | draws %.0f, images/s %.1f, speed %.1f | %.0f KB/min from the disc'%(len(c),100*sum(x[1]+x[2]==0 for x in c)/n,sum(x[1] for x in c)/n,sum(x[2] for x in c)/n,sum(x[3] for x in s)/len(s),sum(x[2] for x in s)/len(s),sum(x[1] for x in s)/len(s),sum(q)/max(1e-9,len(q)*5/60)))
    low=sorted(x[2] for x in s); print('  slowest 5 s: %s images/s'%low[:6], '| end:',T[-1] if T else '')
    # what an average hides: the drops, one by one
    slow=[(float(a),int(m),l) for a,m,l in re.findall(r'^\s*([\d.]+) \[SLOW\] (\d+) ms(.*)$',t,re.M)]
    made=[(int(m),float(a)) for a,m in re.findall(r'^\s*([\d.]+) \[STAT\] buildings.*?too near\), (\d+) made',t,re.M)]
    print('  images over 100 ms: %d%s | 5 s under 15 images/s: %d of %d | models made in 5 s: at most %s'%(len(slow),', worst '+', '.join('%d ms at %.0f s'%(m,a) for a,m,_ in sorted(slow,key=lambda x:-x[1])[:3]) if slow else '',sum(x[2]<15 for x in s),len(s),'%d at %.0f s'%max(made) if made else '?'))
    if made and max(made)[0]>8000: print('  *** MODELS MADE AGAIN AND AGAIN ***')
