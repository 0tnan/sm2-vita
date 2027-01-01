# thr59.py <sim run with SM2_CACHE> <sym> : the main thread, instructions and misses by kind of code, per vblank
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
m=max(T,key=lambda t:sum(c for a,sz,c,n in T[t] if nm(a).startswith('f_')))
K=collections.defaultdict(lambda:[0]*5); F=collections.Counter()
def kind(n): return 'game' if n[:2]=='f_' else 'jit' if n=='jit' else 'support' if n.startswith('ee_') or n in('run','find','enter','has') else 'emulator'
for a,sz,c,n in T[m]: K[kind(nm(a))][0]+=c*n; F[nm(a)]+=c*n
for l in open(R+'/prof1.miss'):
    p=l.split()
    if int(p[0],16)==m:
        q=[int(x) for x in p[2:11]]; k=K[kind(nm(int(p[1],16)))]; k[1]+=q[0]+q[1]; k[2]+=q[4]; k[3]+=q[2]+q[3]-q[8]; k[4]+=q[8]
print(R,vb,'vblanks; per vblank: instructions, L1 data misses, L1 code misses, L2 data, L2 code')
for k,v in sorted(K.items()): print('  %-9s'%k,' '.join('%9.0f'%(x/vb) for x in v))
print('  total    ',' '.join('%9.0f'%(sum(v[i] for v in K.values())/vb) for i in range(5)))
print('  not game:',', '.join('%s %.1fk'%(n[:40],c/vb/1e3) for n,c in [x for x in F.most_common(400) if x[0][:2]!='f_'][:14]))
