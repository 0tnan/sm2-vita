# window107.py <run folder> <sym> <thread> [samples in a window] : the stretches where a thread stays in one place (a pc within 64 bytes, or one function), profil.bin
import sys,struct,re,bisect,collections
d,sym,thread=sys.argv[1:4]; W=int(sys.argv[4]) if len(sys.argv)>4 else 40; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; log=open(d+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo
def name(a):
    a=(a&~1)-slide
    return S[bisect.bisect_right(A,a)-1][1].split('(')[0] if A[0]<=a<=A[-1]+0x4000 else None
b=open(d+'/profil.bin','rb').read(); cnt=struct.unpack('<5I',b[:20]); N=('emu','vif1','gs','vif2','spu')
for k in range(5):
    if N[k]==thread: o=20+8*sum(cnt[:k]); n=cnt[k]
R=[struct.unpack_from('<2I',b,o+8*i) for i in range(n)]
F=[name(p) or 'system %x <- %s'%(p>>4<<4,name(l&~0x40000000)) for p,l in R]
G=collections.Counter(F); i=0; out=[]
while i+W<=n:
    c=collections.Counter(F[i:i+W]); f,k=c.most_common(1)[0]
    if k>=W*.6 and G[f]/n<.3: out.append((i,f,k,c.most_common(4))); i+=W
    else: i+=5
for i,f,k,c in out[:60]: print(i,'|',' ; '.join('%d %s'%(v,x[:70]) for x,v in c),'| pcs',' '.join('%x*%d'%(p-slide,m) for p,m in collections.Counter(p&~1 for p,_ in R[i:i+W]).most_common(5)))
print(n,'samples;',G.most_common(6))
