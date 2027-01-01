import re,sys
# for each 5 s block: does a line of another thread fall inside the watch thread's lines? and the longest gap reported by the next block
P=[]
for l in open(sys.argv[1],errors='replace'):
    m=re.match(r'\s*([\d.]+) (\[(\w+)\].*)',l)
    if m: P.append((float(m[1]),m[3],m[2]))
own={'STAT','IMAGES','SLOW','GAME','PARTS','CACHE'}
starts=[i for i,p in enumerate(P) if '[STAT] speed' in p[2]]
R=[]
for a,b in zip(starts,starts[1:]):
    seg=P[a:b]
    last=max(i for i,p in enumerate(seg) if p[1] in own)
    end=seg[last][0]
    inside=[p for p in seg[:last] if p[1] not in own]
    # a line waiting for the lock is stamped before the wait: its time is earlier than the lines written before it
    late=[(seg[i-1][0]-p[0])*1000 for i,p in enumerate(seg) if i and p[1] not in own and p[0]<seg[i-1][0]-0.002]
    lg=[int(re.search(r'image: (\d+) ms',p[2])[1]) for p in P[b:b+40] if 'longest time without' in p[2]][:1]
    if P[a][0]>38 and lg and 'vertices' in P[a][2]: R.append((P[a][0],(end-P[a][0])*1000,len(inside),max(late,default=0),lg[0]))
import statistics as st
for n,q in (('a line of another thread waited > 50 ms',[r for r in R if r[3]>50]),('inside, no wait seen',[r for r in R if r[2] and r[3]<=50]),('none inside',[r for r in R if not r[2]])):
    if q: print('%-42s %3d blocks: burst median %.0f ms, longest gap median %.0f mean %.0f, over 200: %d'%(n,len(q),st.median(r[1] for r in q),st.median(r[4] for r in q),st.mean(r[4] for r in q),sum(r[4]>200 for r in q)))
for r in sorted(R,key=lambda r:-r[4])[:16]: print('  t %.1f burst %.0f ms, lines of others inside %d, longest wait seen %.0f ms -> gap %d'%r)
