# prof45.py <run folder> [sym file] [thread] [n] : where the time goes on the console, by function (profil.bin, src/profile.cpp)
import sys,struct,re,bisect,collections,os
d=sys.argv[1]; sym=sys.argv[2] if len(sys.argv)>2 else __import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/ps2/port/sim/sym.txt'
only=sys.argv[3] if len(sys.argv)>3 else None; N=int(sys.argv[4]) if len(sys.argv)>4 else 40
S=[]
lo=None
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
    if len(p)==3 and p[0] and p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]
log=open(d+'/log.txt',errors='replace').read()
main=int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1
slide=main-lo
b=open(d+'/profil.bin','rb').read(); cnt=struct.unpack('<5I',b[:20]); o=20
names=('emu','vif1','gs','vif2','spu'); end=A[-1]+0x4000
def name(a):
    a-=slide
    if a<A[0] or a>end: return None
    return S[bisect.bisect_right(A,a)-1][1]
images=re.findall(r'since the start: (\d+) images',log); ms=re.findall(r'the longest one [\d.]+ of ([\d.]+)',log)
for t,n in enumerate(cnt):
    raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n]); o+=8*n
    if only and names[t]!=only: continue
    c=collections.Counter(); who=collections.Counter()
    for i in range(n):
        pc,lr=raw[2*i]&~1,raw[2*i+1]&~1
        s=name(pc)
        if s is None: s='(made at run time)' if 0x80000000<pc<0xF0000000 and False else '(outside %03Xxxxxx)'%(pc>>20)
        c[s]+=1
        if s.startswith('sce') or s.startswith('(outside') or s in('__udivsi3','__aeabi_uidivmod','XXH3_64bits','memcpy','memset','__aeabi_memcpy'): who[(s,name(lr) or '(outside)')]+=1
    print('==',names[t],n,'samples; an image is',ms[-1] if ms else '?','ms')
    for s,k in c.most_common(N): print('  %5.1f %%  %s'%(100*k/n,s[:120]))
    if only:
        print('  -- system calls and copies, by caller')
        for (s,w),k in who.most_common(25): print('  %5.1f %%  %s <- %s'%(100*k/n,s[:40],w[:90]))
