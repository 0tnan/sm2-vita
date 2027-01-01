# foot45.py <elf> <sym> <run>... : how widely the code that runs is spread (lines of 32 bytes, pages of 4 KB), main core
import sys,struct,re,collections,bisect
elf,sym=sys.argv[1:3]; runs=sys.argv[3:]
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
pc=collections.Counter()
for run in runs:
    sys.argv=['x',run,sym]; exec(src); n=cnt[0]; raw=struct.unpack('<%dI'%(2*n),b[20:20+8*n])
    for i in range(n):
        s=name(raw[2*i]&~1)
        if s and not s.startswith('(') and not s.startswith('sceKernelDelay'): pc[(raw[2*i]&~1)-slide]+=1
tot=sum(pc.values()); print(tot,'samples in our code')
def cover(size):
    c=collections.Counter()
    for a,k in pc.items(): c[a//size]+=k
    v=sorted(c.values(),reverse=True); out=[]; acc=0; marks=[.5,.8,.9,.95,1]; j=0
    for i,x in enumerate(v):
        acc+=x
        while j<len(marks) and acc>=marks[j]*tot-1e-9: out.append('%d%%: %d (%d KB)'%(marks[j]*100,i+1,(i+1)*size//1024)); j+=1
    return out
for size in (32,64,4096,65536,1<<20): print(size,cover(size))
F=collections.Counter()
for a,k in pc.items(): F[bisect.bisect_right(A,a)-1]+=k
v=F.most_common(); acc=0; sz=0; marks=[.5,.8,.9,.95,.99,1]; j=0
for n,(i,k) in enumerate(v):
    acc+=k; sz+=A[i+1]-A[i]
    while j<len(marks) and acc>=marks[j]*tot-1e-9: print('functions for %d%%: %d, %d KB'%(marks[j]*100,n+1,sz//1024)); j+=1
