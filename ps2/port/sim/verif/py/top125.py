# top125.py <run> <sym> <thread: emu vif1 gs vif2 iop> [n] : where one thread is, ms for an image (needs FIXED and PROFILE)
import sys,struct,re,bisect,collections
d,sym,th=sys.argv[1:4]; N=int(sys.argv[4]) if len(sys.argv)>4 else 30; t=('emu','vif1','gs','vif2','iop').index(th); S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; log=open(d+'/log.txt',errors='replace').read()
slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo; ms=float(re.search(r'\[FIXED\].*? s: ([\d.]+) ms',log)[1])
b=open(d+'/profil.bin','rb').read(); n=struct.unpack('<5I',b[:20]); o=20+8*sum(n[:t]); c=collections.Counter(); L=collections.defaultdict(collections.Counter)
nm=lambda a: S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<=A[-1]+0x4000 else 'outside'
for i in range(n[t]):
    pc,lr=struct.unpack_from('<2I',b,o+8*i)
    if t==3 and pc>>28 in (0xC,0xD,0xA,0xB): pc^=0x40000000
    f=nm((pc&~1)-slide); c[f]+=1; L[f][nm((lr&~1)-slide)]+=1
print(th,'of an image of %.1f ms'%ms)
for s,v in c.most_common(N): print('  %5.2f ms  %-90s < %s'%(ms*v/n[t],s[:90],', '.join('%s %d%%'%(k[:38],100*w/v) for k,w in L[s].most_common(2))))
