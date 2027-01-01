# tlb68.py <sim run> <sym> : misses of each thread, for a vertical blank (L1 data read, L1 data write, L2 data, L1 code, L2 code, TLB)
import sys,struct,bisect,collections
R,sym=sys.argv[1:3]; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]; nm=lambda a:S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<0xA0000000 else 'jit'
vb=struct.unpack_from('<I',open(R+'/prof1.bin','rb').read())[0]
T=collections.defaultdict(lambda:[0]*10); W=collections.defaultdict(lambda:collections.Counter()); G=collections.defaultdict(lambda:collections.Counter())
for l in open(R+'/prof1.miss'):
    p=l.split(); t=int(p[0],16); a=int(p[1],16)&~1; q=[int(x) for x in p[2:12]]
    for i in range(10): T[t][i]+=q[i]
    W[t][nm(a)]+=q[5]; G[t][nm(a)]+=q[2]+q[3]-q[8]
print(R,'vblanks',vb)
for t,q in sorted(T.items(),key=lambda x:-x[1][5])[:7]:
    top=G[t].most_common(1)[0][0][:40]
    print('  thread %x (%s): L1d r %6.0f w %6.0f | L2 data %6.0f | L1i %6.0f | L2 code %6.0f | TLB data %6.0f code %6.0f'%(t,W[t].most_common(1)[0][0][:40],q[0]/vb,q[1]/vb,(q[2]+q[3]-q[8])/vb,q[4]/vb,q[8]/vb,q[5]/vb,q[9]/vb))
