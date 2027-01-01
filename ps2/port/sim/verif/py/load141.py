# load141.py <reference run> <run>... : long free runs at equal load. For each 5 s window: ms per image against draws, vertices, conversions and scenes;
# the law is fitted on the reference run, then the others are compared with what it foresees.
import re,sys
def rows(r):
    t=open('vita-bench/%s/log.txt'%r,errors='replace').read(); o=[]
    for m in re.finditer(r'\[STAT\] speed ([\d.]+) vblank/s, ([\d.]+) images/s, EE ([\d.]+) M/s \| per image: (\d+) draws, (\d+) scenes, (\d+) vertices, (\d+) conv',t):
        s,f,e,d,c,v,k=map(float,m.groups())
        if f>5 and d>200: o.append((1000/f,[1,d/1000,v/1e5,k/1000,c/10]))
    return o[3:]
def solve(A,b):
    n=len(b); M=[A[i][:]+[b[i]] for i in range(n)]
    for i in range(n):
        p=max(range(i,n),key=lambda j:abs(M[j][i])); M[i],M[p]=M[p],M[i]
        for j in range(n):
            if j!=i:
                q=M[j][i]/M[i][i]; M[j]=[x-q*y for x,y in zip(M[j],M[i])]
    return [M[i][n]/M[i][i] for i in range(n)]
R=rows(sys.argv[1]); n=5
w=solve([[sum(x[i]*x[j] for _,x in R) for j in range(n)] for i in range(n)],[sum(y*x[i] for y,x in R) for i in range(n)])
print('law',[round(x,2) for x in w])
for r in sys.argv[1:]:
    Q=rows(r); d=[y-sum(a*b for a,b in zip(w,x)) for y,x in Q]; m=sum(d)/len(d); s=(sum((x-m)**2 for x in d)/len(d))**.5
    print('%-9s %3d windows: %.2f ms an image, load %s, against the law %+.2f ms (+-%.2f)'%(r,len(Q),sum(y for y,_ in Q)/len(Q),[round(sum(x[i] for _,x in Q)/len(Q),3) for i in range(1,n)],m,2*s/len(d)**.5))
