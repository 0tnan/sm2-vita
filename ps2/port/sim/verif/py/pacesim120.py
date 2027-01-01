# pacesim120.py <run>... : from pas.bin, what other ways to choose the time of each image, and when to show it, would give
import sys,struct,statistics as st
R0=16.683
def load(d):
    b=open(d+'/pas.bin','rb').read(); R=[struct.unpack_from('<3I',b,o) for o in range(0,len(b)-11,12)]
    A=[(u/1000,v/4.5) for w,u,v in R if w==0]; G=[u/1000 for w,u,v in R if w==1]; S=[u/1000 for w,u,v in R if w==2]
    A=[a for i,a in enumerate(A) if i==0 or a[1]!=A[i-1][1]]; return A,G,S
def align(A,S):
    r=[]
    for s in range(-60,61):
        q=[S[i]-A[i+s][0] for i in range(len(S)) if 0<=i+s<len(A)]
        if min(q)<8: continue
        z=[((S[i]-S[i-1])-(A[i+s][1]-A[i+s-1][1]))**2 for i in range(1,len(S)) if 1<=i+s<len(A)]
        r.append((sum(min(x,3600) for x in z)/len(z),s))
    r.sort(); return r[0][1]
def rate(name,D,T):
    e=[(D[i]-D[i-1])-(T[i]-T[i-1]) for i in range(1,len(D)) if T[i]-T[i-1]<150 and D[i]-D[i-1]<150]
    ch=[round((D[i]-D[i-1])/R0)!=round((D[i-1]-D[i-2])/R0) for i in range(2,len(D))]
    v=[(T[i]-T[i-1])/(D[i]-D[i-1]) for i in range(1,len(D)) if D[i]>D[i-1]]
    print('  %-44s rms %5.1f ms, over 12 ms %3.0f %%, over 20 ms %3.0f %%, changes %3.0f %%'%(name,(sum(x*x for x in e)/len(e))**.5,100*sum(abs(x)>12 for x in e)/len(e),100*sum(abs(x)>20 for x in e)/len(e),100*sum(ch)/len(ch)))
for d in sys.argv[1:]:
    A,G,S=load(d); s=align(A,S); K=[i for i in range(len(S)) if 0<=i+s<len(A)]; T=[A[i+s][1] for i in K]; D=[S[i] for i in K]; phase=D[0]
    # when each one was ready: seen at the first refresh after it; given to the GPU by the GS thread at G
    g=0; ready=[]
    print(d.split('/')[-1],'shift',s,'lists',len(A),'given',len(G),'seen',len(S))
    rate('as it is',D,T)
    ref=lambda t: phase+__import__('math').ceil((t-phase)/R0-1e-6)*R0
    def steps(T,follow,quant,floor=0):
        out=[T[0]]; carry=0; m=45.0
        for i in range(1,len(T)):
            dt=T[i]-T[i-1]; carry+=dt
            if dt>150: x=carry
            else:
                m+=(dt-m)*follow; x=m+carry_gain*(carry-m)
                if quant: x=max(round(x/R0),2)*R0
                x=max(x,floor)
            carry-=x; out.append(out[-1]+x)
        return out
    def show(T,D,lead):
        # an image is ready R0 before it was seen at the latest; held until its time + L, L follows what is late
        out=[D[0]]; L=D[0]-T[0]+lead; h=0
        for i in range(1,len(T)):
            ready=D[i]; want=T[i]+L
            t=max(ready,ref(want-R0/2),out[-1]+R0)
            if ready>want+R0/2: L+= (ready-want)*0.5
            else: L-=0.3
            h+=t-ready; out.append(t)
        return out,h/len(T)
    for carry_gain in (0.1,0.2,0.4):
        for follow in (0.05,0.15):
            for quant in (0,1):
                T2=steps(T,follow,quant); rate('steps gain %.1f follow %.2f quant %d'%(carry_gain,follow,quant),D,T2)
                D2,h=show(T2,D,0); rate('   and held (%.0f ms more)'%h,D2,T2)
