# thr88.py <sim run> <sym> <a name the thread has> [n] [a name it must not have] : one thread, by function
import sys,struct,bisect,collections
R,sym,has=sys.argv[1:4]; N=int(sys.argv[4]) if len(sys.argv)>4 else 40; no=sys.argv[5] if len(sys.argv)>5 else '\0'; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]; nm=lambda a:S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<0xA0000000 else 'jit'
f=open(R+'/prof1.bin','rb').read(); vb,nt=struct.unpack_from('<2I',f); o=8
for _ in range(nt):
    tid,nb=struct.unpack_from('<2I',f,o); o+=8; c=collections.Counter()
    for _ in range(nb):
        a,sz,n=struct.unpack_from('<3I',f,o); o+=12+(sz&~1); c[nm(a&~1)]+=(sz&~1)*n
    if any(has in k for k in c) and not any(k.startswith(no) for k in c):
        s=sum(c.values()); print('%x: %.0f KB of instructions per vblank'%(tid,s/vb/1024))
        for k,v in c.most_common(N): print('  %5.1f %%  %s'%(100*v/s,k[:110]))
