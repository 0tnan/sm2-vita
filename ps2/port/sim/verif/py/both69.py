# both69.py <sym> <run with the city> <run without> <thread> [n] : ms for an image by function, with, without, and what the city costs
import sys,struct,re,bisect,collections
sym,r1,r0,th=sys.argv[1:5]; N=int(sys.argv[5]) if len(sys.argv)>5 else 45
S=[]; lo=None
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
    if len(p)==3 and p[0] and p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]
def load(d):
    log=open(d+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo
    ms=float(re.search(r'\[FIXED\].*? s: ([\d.]+) ms',log)[1]); b=open(d+'/profil.bin','rb').read(); cnt=struct.unpack('<5I',b[:20]); o=20; c=collections.Counter()
    for t,n in enumerate(cnt):
        raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n]); o+=8*n
        if ('emu','vif1','gs','vif2','spu')[t] not in th.split('+'): continue
        for i in range(n):
            a=(raw[2*i]&~1)-slide
            s=S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<=A[-1]+0x4000 else '(system)'
            s=re.sub(r'\(.*','',s) if s!='(system)' else s
            c[s]+=ms/n
    return c,ms
a,ma=load(r1); b,mb=load(r0)
print('%s: an image %.1f ms with the city, %.1f without; thread(s) %s: %.1f and %.1f outside of the system'%(r1,ma,mb,th,sum(v for k,v in a.items() if k!='(system)' and k!='sceKernelDelayThread'),sum(v for k,v in b.items() if k!='(system)' and k!='sceKernelDelayThread')))
d={k:a[k]-b[k] for k in set(a)|set(b)}
for k in sorted(d,key=lambda k:-d[k])[:N]: print('  %5.2f  (%5.2f - %5.2f)  %s'%(d[k],a[k],b[k],k[:90]))
