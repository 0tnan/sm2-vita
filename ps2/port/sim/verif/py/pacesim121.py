# pacesim121.py <run>... : the game's steps and the images in whole refreshes of the screen (what pace.cpp does), on recorded times
import sys,math,importlib.util,os
sp=importlib.util.spec_from_file_location('p',os.path.dirname(os.path.abspath(__file__))+'/pacesim120.py'); a=sys.argv[1:]; sys.argv=['x']; p=importlib.util.module_from_spec(sp); sp.loader.exec_module(p); R=p.R0
def steps(T,gain,follow,hyst):
    N=[3]; c=0; m=2.7; prev=3
    for i in range(1,len(T)):
        d=(T[i]-T[i-1])/R; c+=d
        if d>9: N.append(0); c=0; continue
        m+=(d-m)*follow; w=m+gain*(c-m)
        n=prev if abs(w-prev)<hyst else max(2,round(w)); N.append(n); c-=n; prev=n
    return N
def show(N,D,phase,calm,most=2):
    V=[round((d-phase)/R) for d in D]; out=[V[0]]; aim=V[0]; slack=[]; late=0; h=0
    for i in range(1,len(V)):
        v=max(V[i],out[-1]+1); aim=aim+N[i] if N[i] else v
        if aim>v+most: aim=v+most
        if v>aim: late+=1; aim=v; slack=[]
        slack.append(aim-v)
        if len(slack)>=calm and min(slack[-calm:])>=1 and aim>v: aim-=1; slack=[]
        h+=aim-v; out.append(aim)
    return out,late,h*R/len(V)
for d in a:
    A,G,S=p.load(d); s=p.align(A,S); K=[i for i in range(len(S)) if 0<=i+s<len(A)]; T=[A[i+s][1] for i in K]; D=[S[i] for i in K]
    print(d.split('/')[-1]); p.rate('as it is',D,T)
    for gain,follow,hyst in ((.2,.1,.5),(.2,.1,.7),(.35,.1,.5),(.35,.1,.7),(.35,.05,.7),(.5,.1,.6),(.3,.2,.6)):
        N=steps(T,gain,follow,hyst); T2=[0]
        for n in N[1:]: T2.append(T2[-1]+(n or 9)*R)
        dr=[T2[i]-(T[i]-T[0]) for i in range(len(T))]
        for calm in (15,40):
            o,late,h=show(N,D,D[0],calm); e=[(o[i]-o[i-1])-N[i] for i in range(1,len(o)) if N[i]]
            print('  gain %.2f follow %.2f keep %.1f calm %2d: wrong by one refresh %4.1f %%, by more %4.1f %%, rms %4.1f ms | changes %3.0f %% | held %4.1f ms more | game time off by %.0f to %.0f ms'%(gain,follow,hyst,calm,100*sum(abs(x)==1 for x in e)/len(e),100*sum(abs(x)>1 for x in e)/len(e),R*(sum(x*x for x in e)/len(e))**.5,100*sum(o[i]-o[i-1]!=o[i-1]-o[i-2] for i in range(2,len(o)))/len(o),h,min(dr),max(dr)))
