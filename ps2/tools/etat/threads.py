# threads.py <ram> : the script's threads: function, position in it
import struct,sys,re
r=open(sys.argv[1],'rb').read()[:0x2000000]
W=struct.unpack('<%dI'%(len(r)//4),r); u=lambda a: W[(a&0x1FFFFFF)>>2]
F={}
for m in re.finditer(rb'[A-Za-z_]\w*\([\w, ]*\)\0',r):
    a=m.start()
    if a&3: continue
    b=a-0x24
    if b<0x100000: continue
    code,n=u(a-0x18),u(a-0x14)
    if 0x600000<code<0x2000000 and 0<n<0x20000 and u(a-0x20)==a: F[b+0]=(m.group()[:-1].decode(),code,n)
print(len(F),'functions')
if '-f' in sys.argv:
    for b,(n,c,l) in sorted(F.items()): print('%08X %08X %5X %s'%(b,c,l,n))
hits=[]
for i,x in enumerate(W):
    for d in (0,):
        if x in F or (x-0) in F:
            n,c,l=F[x]
            for k in range(-16,24):
                if k and 0<=i+k<len(W) and c<=W[i+k]<c+2*l and W[i+k]!=c: hits.append((4*i,k,n,W[i+k]-c))
from collections import Counter
print(Counter(h[1] for h in hits).most_common(8))
best=Counter(h[1] for h in hits).most_common(1)
for h in hits:
    if best and h[1]==best[0][0]: print('%08X %-60s +%X'%(h[0],h[2],h[3]), ' '.join('%08X'%W[h[0]//4+k] for k in range(-6,14)))
import bisect
R=sorted((c,c+2*l,n,b) for b,(n,c,l) in F.items()); K=[x[0] for x in R]
lo,hi=min(K),max(x[1] for x in R); print('code %X..%X'%(lo,hi))
def fn(x):
    i=bisect.bisect_right(K,x)-1
    if i>=0 and R[i][0]<=x<R[i][1]: return R[i]
cnt=Counter(); 
for i,x in enumerate(W):
    a=4*i
    if lo<=x<hi and not (0xA40000<=a<0xB00000):
        q=fn(x)
        if q and x!=q[0]: print('%08X: %-50s +%X'%(a,q[2],x-q[0]),' '.join('%08X'%W[i+k] for k in range(-8,8)))
