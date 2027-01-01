# all62.py <sim run> <sym> : every thread, per vblank
import sys,struct,bisect,collections
R,sym=sys.argv[1:3]; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]; nm=lambda a:S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<0xA0000000 else 'jit'
f=open(R+'/prof1.bin','rb').read(); vb,nt=struct.unpack_from('<2I',f); o=8; T={}
def count(sz,code):
    if not sz&1: return len(code)//4
    k=i=0
    while i<len(code): h=code[i]|code[i+1]<<8; i+=4 if h>>11 in(29,30,31) else 2; k+=1
    return k
M=collections.defaultdict(lambda:[0]*9)
for l in open(R+'/prof1.miss'):
    p=l.split(); m=M[int(p[0],16)]
    for i,x in enumerate(p[2:11]): m[i]+=int(x)
print('per vblank: instructions, L1D misses (read, write), L1I, L2 (read, write), of which code; the busiest function')
for _ in range(nt):
    tid,nb=struct.unpack_from('<2I',f,o); o+=8; n=0; F=collections.Counter()
    for _ in range(nb):
        a,sz,c=struct.unpack_from('<3I',f,o); o+=12; k=count(sz,f[o:o+(sz&~1)]); o+=sz&~1; n+=c*k; F[nm(a)]+=c*k
    m=M[tid]
    if n/vb>5000: print('%9.0f  %7.0f %7.0f %7.0f %7.0f %7.0f %7.0f  %s'%(n/vb,*(m[i]/vb for i in (0,1,4,2,3,8)),F.most_common(1)[0][0][:60]))
