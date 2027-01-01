# l2who.py <sim run> <sym> [n] : who brings lines into the L2 (reads, writes), all threads, per vblank
import sys,struct,bisect,collections
R,sym=sys.argv[1:3]; N=int(sys.argv[3]) if len(sys.argv)>3 else 25; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]; nm=lambda a:S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<0xA0000000 else 'jit'
f=open(R+'/prof1.bin','rb').read(); vb,nt=struct.unpack_from('<2I',f)
o=8; I=collections.Counter()
for _ in range(nt):
    tid,nb=struct.unpack_from('<2I',f,o); o+=8
    for _ in range(nb):
        a,sz,c=struct.unpack_from('<3I',f,o); o+=12+(sz&~1); I[(tid,nm(a&~1))]+=c*(sz&~1)//4
D=collections.defaultdict(lambda:[0,0,0]); T=collections.Counter()
for l in open(R+'/prof1.miss'):
    p=l.split(); q=[int(x) for x in p[2:11]]; t=int(p[0],16); k=(t,nm(int(p[1],16)&~1))
    D[k][0]+=q[2]-q[8]; D[k][1]+=q[3]; D[k][2]+=q[8]; T[t]+=q[2]+q[3]
tot=sum(T.values()); print('L2 lines brought in per vblank: %d;'%(tot/vb),' '.join('%x:%d'%(t,k/vb) for t,k in T.most_common(8)))
g=[k for k in D if k[1].startswith('f_')]; print('the game: data %d + %d, code %d'%tuple(sum(D[k][i] for k in g)/vb for i in range(3)))
print('  data read, written, code, instructions/1000')
for k,v in sorted(D.items(),key=lambda x:-sum(x[1])):
    if k[1].startswith('f_'): continue
    print('  %6d %6d %6d %7.1f  %x %s'%(v[0]/vb,v[1]/vb,v[2]/vb,I[k]/vb/1000,k[0],k[1][:100])); N-=1
    if N<=0: break
