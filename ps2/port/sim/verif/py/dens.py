# dens.py <elf> <sym> <run>.. : for the functions that take the most time, part of their lines ever seen running
import sys,struct,re,collections,bisect
elf,sym=sys.argv[1:3]; runs=sys.argv[3:]
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
pc=collections.Counter()
for run in runs:
    sys.argv=['x',run,sym]; exec(src); n=cnt[0]; raw=struct.unpack('<%dI'%(2*n),b[20:20+8*n])
    for i in range(n):
        s=name(raw[2*i]&~1)
        if s and s.startswith('f_'): pc[(raw[2*i]&~1)-slide]+=1
F=collections.Counter(); L=collections.defaultdict(set)
for a,k in pc.items():
    i=bisect.bisect_right(A,a)-1; F[i]+=k; L[i].add(a//32)
for i,k in F.most_common(25): print(hex(A[i]),name(A[i]+slide),k,'samples',(A[i+1]-A[i])//32,'lines',len(L[i]),'seen')
