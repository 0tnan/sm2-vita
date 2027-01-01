# pace119.py <run folder>... : how regular the images are. For each one: the time the game moved everything by, and the time the image before stayed on the screen.
import sys,struct,statistics as st,collections
for d in sys.argv[1:]:
    b=open(d+'/pas.bin','rb').read(); R=[struct.unpack_from('<3I',b,o) for o in range(0,len(b)-11,12)]
    A=[(u,v*1000/4500) for w,u,v in R if w==0]; G=[u for w,u,v in R if w==1]; S=[u for w,u,v in R if w==2]
    A=[a for i,a in enumerate(A) if i==0 or a[1]!=A[i-1][1]] # one list for each pass of the main loop
    # which image shows which list: the shift for which the intervals look most alike
    def judder(k,a,b):
        J=[]
        for i in range(a,b):
            if i+k<1 or i+k>=len(A): continue
            J.append(((S[i]-S[i-1])/1000,A[i+k][1]-A[i+k-1][1]))
        return J
    n=len(S); best=None
    # by the clock: an image cannot be seen before it was asked; the last list asked at least 25 ms before it
    J=[]; j=0; L=[]
    k=0; W=200 # the shift is looked for again every W images
    for a in range(1,n,W):
        c=[]
        for s in range(-400,401):
            q=[S[i]-A[i+s][0] for i in range(a,min(a+W,n)) if 0<=i+s<len(A)]
            if len(q)>W//2 and min(q)>8000: c.append((st.mean(q),s))
        if not c: continue
        cand=sorted(c)[:3]; r=[]
        for lat,s in cand:
            z=judder(s,a,min(a+W,n)); r.append((sum((x-y)**2 for x,y in z if x<200 and y<200)/max(1,len(z)),lat,s))
        r.sort(); J+=judder(r[0][2],a,min(a+W,n)); L.append(r[0][1]/1000)
    J=[(x,y) for x,y in J if 0<x<200 and 0<y<200]
    e=[x-y for x,y in J]; rms=(sum(x*x for x in e)/len(e))**.5
    print('%s: %d lists, %d images seen, latency %.0f ms'%(d.split('/')[-1],len(A),n,st.mean(L)))
    print('  on the screen %.1f ms (spread %.1f), the game moved by %.1f ms (spread %.1f); difference: rms %.1f ms, over 12 ms %.0f %%, over 20 ms %.0f %%'%(st.mean(x for x,_ in J),st.pstdev([x for x,_ in J]),st.mean(y for _,y in J),st.pstdev([y for _,y in J]),rms,100*sum(abs(x)>12 for x in e)/len(e),100*sum(abs(x)>20 for x in e)/len(e)))
    c=collections.Counter(round(x/16.683) for x,_ in J); print('  refreshes:',' '.join('%d: %.0f %%'%(k,100*v/len(J)) for k,v in sorted(c.items())),'| changes from one image to the next: %.0f %%'%(100*sum(round(J[i][0]/16.683)!=round(J[i-1][0]/16.683) for i in range(1,len(J)))/len(J)))
    c=collections.Counter(round(y/20)*20 for _,y in J); print('  game:',' '.join('%d ms: %.0f %%'%(k,100*v/len(J)) for k,v in sorted(c.items())))
