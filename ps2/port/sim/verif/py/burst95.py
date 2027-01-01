# burst95.py <run folder> <sym> <thread> [least ms] [n] : what a thread does while it works for that long without a rest (profil.bin: about a sample each ms),
# against what it does the rest of the time
import sys,struct,re,bisect,collections
d,sym,thread=sys.argv[1:4]; least=int(sys.argv[4]) if len(sys.argv)>4 else 75; N=int(sys.argv[5]) if len(sys.argv)>5 else 25; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; log=open(d+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo
def name(a):
    a=(a&~1)-slide
    return S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<=A[-1]+0x4000 else None
b=open(d+'/profil.bin','rb').read(); cnt=struct.unpack('<5I',b[:20]); t=('emu','vif1','gs','vif2','spu').index(thread); o=20+8*sum(cnt[:t]); X=[]
for i in range(cnt[t]):
    pc,lr=struct.unpack_from('<2I',b,o+8*i); scan=t==3 and lr>>28 in (0xC,0xD,0xA,0xB)
    if scan: lr^=0x40000000
    f=name(pc); w=name(lr)
    X.append((None if (f is None and w is None) or f=='sceKernelDelayThread' else (f or '(system)'),w,scan))
runs=[]; i=0
while i<len(X):
    j=i; gap=0; last=i
    while j<len(X) and gap<3:
        if X[j][0] is None: gap+=1
        else: gap=0; last=j
        j+=1
    if X[i][0] is not None and last-i+1>=least: runs.append((i,last+1))
    i=max(j,i+1)
long_=collections.Counter(); rest=collections.Counter(); inside=set()
for a,z in runs: inside.update(range(a,z))
for i,(f,w,s) in enumerate(X):
    if f is None: continue
    k=f if f!='(system)' and not f.startswith(('sce','mem')) else '%s <- %s'%(f,(w or '?')[:60])
    (long_ if i in inside else rest)[k]+=1
nl,nr=sum(long_.values()),sum(rest.values())
print('%s %s: %d stretches of %d ms or more, %d samples in them, %d outside of them'%(d.split('/')[-1],thread,len(runs),least,nl,nr))
print('  lengths:',' '.join('%d@%d'%(z-a,a) for a,z in runs[:24]))
if nl:
    for k in sorted(set(long_)|set(rest),key=lambda k:-(long_[k]/nl-rest[k]/max(1,nr)))[:N]: print('  %5.1f %% (else %4.1f %%)  %s'%(100*long_[k]/nl,100*rest[k]/max(1,nr),k[:120]))
