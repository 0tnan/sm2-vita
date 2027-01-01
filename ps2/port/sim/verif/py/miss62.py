# miss62.py <sim run> <sym> : misses of the game's code by block (main thread): how concentrated they are
import sys,struct,bisect,collections
R,sym=sys.argv[1:3]; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]; nm=lambda a:S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<0xA0000000 else 'jit'
f=open(R+'/prof1.bin','rb').read(); vb,nt=struct.unpack_from('<2I',f); o=8; T={}
for _ in range(nt):
    tid,nb=struct.unpack_from('<2I',f,o); o+=8; L={}
    for _ in range(nb):
        a,sz,c=struct.unpack_from('<3I',f,o); o+=12+(sz&~1); L[a&~1]=(sz&~1,c)
    T[tid]=L
m=max(T,key=lambda t:sum(c for a,(sz,c) in T[t].items() if nm(a).startswith('f_')))
B=T[m]; D=collections.Counter(); C=collections.Counter(); I=collections.Counter()
for l in open(R+'/prof1.miss'):
    p=l.split()
    if int(p[0],16)!=m: continue
    a=int(p[1],16)&~1; q=[int(x) for x in p[2:11]]
    if nm(a).startswith('f_'): D[a]+=q[2]+q[3]-q[8]; C[a]+=q[8]; I[a]+=q[4]
def show(N,what):
    t=sum(N.values()); s=0; print('== %s: %.0f per vblank in %d blocks'%(what,t/vb,len(N))); L=N.most_common()
    marks=[10,30,100,300,1000,3000,10000]
    for i,(a,k) in enumerate(L):
        s+=k
        if i+1 in marks: print('   the first %d: %.0f %%'%(i+1,100*s/t),end='')
    print()
    for a,k in L[:14]: print('   %6.0f  %08X %s size %d run %.0f times a vblank'%(k/vb,a,nm(a),B.get(a,(0,0))[0],B.get(a,(0,0))[1]/vb))
show(D,'L2 data'); show(C,'L2 code'); show(I,'L1 code')
# code: by how often the block runs in the 40 vblanks
H=collections.Counter(); R1=collections.Counter()
for a,k in C.items():
    n=B.get(a,(0,0))[1]/vb*2.9; b=0 if n<1.5 else 1 if n<4 else 2 if n<16 else 3 if n<100 else 4
    H[b]+=k; R1[b]+=B.get(a,(0,0))[1]*max(1,(B.get(a,(0,0))[0]+31)//32)
for b,n in enumerate(('once an image','2-3 times','4-15','16-99','100+')): print('   %-14s L2 code misses %5.0f, lines run %7.0f per vblank'%(n,H[b]/vb,R1[b]/vb))
