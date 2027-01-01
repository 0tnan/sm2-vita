# util62.py <sim run> <sym> : how much of the lines of code touched is run; what the instructions are, weighted by the misses
import sys,struct,bisect,collections
R,sym=sys.argv[1:3]; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]; nm=lambda a:S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<0xA0000000 else 'jit'
f=open(R+'/prof1.bin','rb').read(); vb,nt=struct.unpack_from('<2I',f); o=8; T={}
for _ in range(nt):
    tid,nb=struct.unpack_from('<2I',f,o); o+=8; L=[]
    for _ in range(nb):
        a,sz,c=struct.unpack_from('<3I',f,o); o+=12+(sz&~1); L.append((a&~1,sz&~1,c))
    T[tid]=L
m=max(T,key=lambda t:sum(c for a,sz,c in T[t] if nm(a).startswith('f_')))
im=vb/2.9
H=collections.defaultdict(int); mx=collections.defaultdict(int)
for a,sz,c in T[m]:
    if not nm(a).startswith('f_'): continue
    for h in range(a,a+sz,2): H[h]=max(H[h],c)
for h,c in H.items(): mx[h>>5]=max(mx[h>>5],c)
for lo,n in ((0.5,'at least every other image'),(0.9,'every image'),(4,'4 times an image'),(16,'16 times'),(100,'100 times')):
    k=[l for l,c in mx.items() if c>=lo*im]; ks=set(k); u=sum(2 for h,c in H.items() if h>>5 in ks and c>=lo*im)
    print('%-28s %6d lines = %5.0f KB, %.0f %% of their bytes run that much'%(n,len(k),len(k)/32,100*u/(32*max(1,len(k)))))
