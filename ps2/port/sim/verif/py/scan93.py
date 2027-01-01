# scan93.py <run folder> <sym> [n] : where the second half's thread spends its way to its start (samples marked by profile.cpp)
import sys,struct,re,bisect,collections
d,sym=sys.argv[1:3]; N=int(sys.argv[3]) if len(sys.argv)>3 else 40; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; log=open(d+'/log.txt',errors='replace').read()
slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo; ms=float(re.search(r'\[FIXED\].*? s: ([\d.]+) ms',log)[1])
b=open(d+'/profil.bin','rb').read(); n=struct.unpack('<5I',b[:20]); o=20+8*sum(n[:3]); c=collections.Counter(); k=0
for i in range(n[3]):
    pc,lr=struct.unpack_from('<2I',b,o+8*i)
    if pc>>28 not in (0xC,0xD,0xA,0xB): continue  # the mark is in the address (in lr up to g114: most were lost)
    pc^=0x40000000; a=(pc&~1)-slide; k+=1; c[S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<=A[-1]+0x4000 else 'outside']+=1
print('on its way: %.1f ms of an image of %.1f'%(ms*k/n[3],ms))
for s,v in c.most_common(N): print('  %5.2f ms  %s'%(ms*v/n[3],s[:120]))
