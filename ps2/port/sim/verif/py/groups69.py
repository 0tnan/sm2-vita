# groups69.py <run> <sym> <thread> : the profile of a thread by module, waiting put aside; ms for an image
import sys,struct,re,bisect,collections
d,sym,only=sys.argv[1:4]; S=[]; lo=None
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
    if len(p)==3 and p[0] and p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; log=open(d+'/log.txt',errors='replace').read()
slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo; end=A[-1]+0x4000
def name(a):
    a-=slide
    return None if a<A[0] or a>end else S[bisect.bisect_right(A,a)-1][1]
b=open(d+'/profil.bin','rb').read(); cnt=struct.unpack('<5I',b[:20]); o=20; names=('emu','vif1','gs','vif2','spu')
f=re.search(r'\[FIXED\].*?: ([\d.]+) ms for an image',log); ms=float(f[1]) if f else float(re.findall(r'the longest one [\d.]+ of ([\d.]+)',log)[-1])
for t,n in enumerate(cnt):
    raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n]); o+=8*n
    if names[t]!=only: continue
    G=collections.Counter(); D=collections.defaultdict(collections.Counter); out=collections.Counter()
    for i in range(n):
        s=name(raw[2*i]&~1)
        if s is None: out['%05Xxxx'%((raw[2*i])>>12)]+=1; g='system / waiting'
        elif s.startswith('f_') or s.startswith('ee_'): g='game code'
        else:
            m=re.match(r'(?:.*? )?((?:\w+::)*\w+)(?:<|::|\(|$)',s); g=re.split(r'::|\(|<',s)[0]
        G[g]+=1; D[g][s or 'x']+=1
    print('==',only,'an image is %.1f ms'%ms)
    for g,k in G.most_common(28): print('  %5.2f ms  %-34s %s'%(k*ms/n,g[:34],', '.join('%s %.2f'%(re.sub(r'\(.*','',s)[-34:],c*ms/n) for s,c in D[g].most_common(3)) if g not in('game code','system / waiting') else ''))
    print('  outside:',', '.join('%s %.2f'%(a,c*ms/n) for a,c in out.most_common(12)))
