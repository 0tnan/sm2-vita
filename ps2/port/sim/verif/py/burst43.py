import re,sys
L=open(sys.argv[1],errors='replace').read().splitlines()
P=[]
for l in L:
    m=re.match(r'\s*([\d.]+) (.*)',l)
    if m: P.append((float(m[1]),m[2]))
B=[]
i=0
while i<len(P):
    if '[STAT] speed' in P[i][1]:
        j=i
        while j+1<len(P) and P[j+1][0]-P[i][0]<3 and '[STAT] speed' not in P[j+1][1] and P[j+1][0]-P[j][0]<0.8: j+=1
        seg=P[i:j+1]
        lg=next((int(re.search(r'image: (\d+) ms',t)[1]) for _,t in seg if 'longest time without a new image' in t),None)
        k=next((n for n,(_,t) in enumerate(seg) if 'longest time without a new image' in t),0)
        steps=[(b[0]-a[0],a[1][:28]) for a,b in zip(seg,seg[1:])]
        v=int(re.search(r'(\d+) vertices',P[i][1])[1])
        B.append(dict(t=P[i][0],D=(seg[-1][0]-seg[0][0])*1000,first=(seg[k][0]-seg[0][0])*1000,n=len(seg),bytes=sum(len(t)+10 for _,t in seg),long=lg,big=max(steps) if steps else (0,''),v=v))
        i=j+1
    else: i+=1
B=[b for b in B if b['t']>38 and b['long']]
D=sorted(b['D'] for b in B); print(sys.argv[1],'blocks',len(B),'burst ms median %.0f p90 %.0f max %.0f'%(D[len(D)//2],D[len(D)*9//10],D[-1]),'lines %.0f bytes %.0f'%(sum(b['n'] for b in B)/len(B),sum(b['bytes'] for b in B)/len(B)))
X=[(a['D'],a['big'],b['long'],a['t']) for a,b in zip(B,B[1:]) if b['v']>20000]
for lo,hi in ((0,150),(150,200),(200,250),(250,300),(300,400),(400,600),(600,9999)):
    q=[x[2] for x in X if lo<=x[0]<hi]
    if q: q.sort(); print('  burst %d-%d ms: %d blocks, longest gap of the NEXT block: median %d, over 200: %d'%(lo,hi,len(q),q[len(q)//2],sum(z>200 for z in q)))
for x in sorted(X,key=lambda x:-x[2])[:14]: print('   gap %d after a burst of %.0f ms at %.1f, longest line %.0f ms (%s)'%(x[2],x[0],x[3],1000*x[1][0],x[1][1]))
