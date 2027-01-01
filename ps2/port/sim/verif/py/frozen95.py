# frozen95.py <run folder> <sym> : samples in a row at the very same place, in code that never waits: the thread was not running (profil.bin)
import sys,struct,re,bisect,collections
d,sym=sys.argv[1:3]; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; log=open(d+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo
def name(a):
    a=(a&~1)-slide
    return S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<=A[-1]+0x4000 else None
b=open(d+'/profil.bin','rb').read(); cnt=struct.unpack('<5I',b[:20]); o=20
for t,n in zip(('emu','vif1','gs','vif2','iop'),cnt):
    raw=struct.unpack_from('<%dI'%(2*n),b,o); o+=8*n; i=0; lengths=collections.Counter(); busy=0; big=[]
    while i<n:
        pc=raw[2*i]; f=name(pc); j=i+1
        while j<n and raw[2*j]==pc and raw[2*j+1]==raw[2*i+1]: j+=1
        if f and not f.startswith('sce'):
            busy+=j-i
            if j-i>1: lengths[j-i]+=1
            if j-i>=8: big.append((j-i,i,f[:40]))
        i=j
    lost=sum((k-1)*v for k,v in lengths.items())
    print('%-4s %6d samples in our code, %5d (%4.1f %%) while it was not running; stops of 2: %d, 3-5: %d, 6-10: %d, more: %d'%(t,busy,lost,100*lost/max(1,busy),lengths[2],sum(v for k,v in lengths.items() if 3<=k<=5),sum(v for k,v in lengths.items() if 6<=k<=10),sum(v for k,v in lengths.items() if k>10)),'|',' '.join('%d ms@%d'%x[:2] for x in sorted(big,reverse=True)[:6]))
