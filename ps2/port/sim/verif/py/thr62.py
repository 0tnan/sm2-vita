# thr62.py <sim run> <sym> <name in a thread> [n] : one thread, by function
import sys,struct,bisect,collections
R,sym=sys.argv[1:3]; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]
f=open(R+'/prof1.bin','rb').read(); vb,nt=struct.unpack_from('<2I',f); o=8; T={}
def count(sz,code):
    if not sz&1: return len(code)//4
    k=i=0
    while i<len(code): h=code[i]|code[i+1]<<8; i+=4 if h>>11 in(29,30,31) else 2; k+=1
    return k
for _ in range(nt):
    tid,nb=struct.unpack_from('<2I',f,o); o+=8; L=[]
    for _ in range(nb):
        a,sz,c=struct.unpack_from('<3I',f,o); o+=12; L.append((a,sz,c,count(sz,f[o:o+(sz&~1)]))); o+=sz&~1
    T[tid]=L
nm=lambda a: S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<0xA0000000 else 'jit'
want=sys.argv[3]; N=int(sys.argv[4]) if len(sys.argv)>4 else 25
m=max(T,key=lambda t:sum(c*n for a,sz,c,n in T[t] if want in nm(a)))
F=collections.defaultdict(lambda:[0]*5)
for a,sz,c,n in T[m]: F[nm(a)][0]+=c*n
for l in open(R+'/prof1.miss'):
    p=l.split()
    if int(p[0],16)==m:
        q=[int(x) for x in p[2:11]]; k=F[nm(int(p[1],16))]; k[1]+=q[0]+q[1]; k[2]+=q[4]; k[3]+=q[2]+q[3]-q[8]; k[4]+=q[8]
cost=lambda v:v[0]*1.1+(v[1]+v[2])*20+(v[3]+v[4])*90
print(R,'per vblank: instructions, L1 data misses, L1 code misses, L2 data, L2 code; rough cycles')
tot=[sum(v[i] for v in F.values())/vb for i in range(5)]; print('  total %9.0f %7.0f %7.0f %7.0f %7.0f  %9.0f'%(*tot,cost(tot)))
for n,v in sorted(F.items(),key=lambda x:-cost(x[1]))[:N]: v=[x/vb for x in v]; print('  %9.0f %7.0f %7.0f %7.0f %7.0f  %9.0f  %s'%(*v,cost(v),n[:80]))
