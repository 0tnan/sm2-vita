# fit69.py <sym console> <console run> <sym sim> <dis sim> <sim run> [<console run> <sim run> ...] : cycles for each kind of event, main thread, game's code: the console's samples by function
# against what the simulator counts in it (least squares, no negative cost). Same functions, the two programs may differ elsewhere
import sys,struct,re,bisect,collections
a=sys.argv[1:]; csym,rest=a[0],a[1:]; pairs=[(rest[0],rest[3])]+list(zip(rest[4::2],rest[5::2])); ssym,sdis=rest[1:3]
def syms(f):
    S=[]; lo=None
    for l in open(f,errors='replace'):
        p=l.rstrip('\n').split(' ',2)
        if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
        if len(p)==3 and p[0] and p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
    S.sort(); return [x for x,_ in S],[n for _,n in S],lo
CA,CN,CL=syms(csym); SA,SN,_=syms(ssym)
X={}
for l in open(sdis):
    if len(l)>10 and l[8]==':':
        p=l[9:].strip().split('\t'); X[int(l[:8],16)]=(re.sub(r'\.w$|\.n$','',p[0]),(p[1] if len(p)>1 else ''))
keys=sorted(X)
F=['instr','mem','fp','branch','call','L1D','L2 data','L1I','L2 code']
import itertools
rows=[]; 
for run,sim in pairs:
    log=open(run+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-CL
    f=re.search(r'\[FIXED\].*?: (\d+) images.*? in ([\d.]+) s: ([\d.]+) ms',log); images=int(f[1]); 
    b=open(run+'/profil.bin','rb').read(); n=struct.unpack('<5I',b[:20])[0]; raw=struct.unpack('<%dI'%(2*n),b[20:20+8*n]); c=collections.Counter()
    for i in range(n):
        x=(raw[2*i]&~1)-slide
        if CA[0]<=x<=CA[-1]: c[CN[bisect.bisect_right(CA,x)-1]]+=1
    percyc=float(f[2])*500e6/n # cycles for each sample
    cyc={k:v*percyc/1500 for k,v in c.items()} # a vblank
    d=open(sim+'/prof1.bin','rb').read(); vb,nt=struct.unpack_from('<2I',d); o=8; best=None; bt=0
    for _ in range(nt):
        tid,nb=struct.unpack_from('<2I',d,o); o+=8; L=[]
        for _ in range(nb):
            ad,sz,k=struct.unpack_from('<3I',d,o); o+=12+(sz&~1); L.append((ad&~1,sz&~1,k))
        s=sum(1 for ad,_,_ in L[:400] if SA[0]<=ad<=SA[-1] and SN[bisect.bisect_right(SA,ad)-1].startswith('f_'))
        if best is None or s>bs: best,bt,bs=L,tid,s
    V=collections.defaultdict(lambda:[0]*len(F))
    for ad,sz,k in best:
        if not SA[0]<=ad<=SA[-1]: continue
        v=V[SN[bisect.bisect_right(SA,ad)-1]]; j=bisect.bisect_left(keys,ad)
        while j<len(keys) and keys[j]<ad+sz:
            m,ops=X[keys[j]]; j+=1; v[0]+=k/vb
            if m[:3] in('ldr','str','ldm','stm') or m[:4] in('vldr','vstr','vld1','vst1','vldm','vstm','push','vpus') or m=='pop': v[1]+=k/vb
            elif m[0]=='v': v[2]+=k/vb
            elif m in('bl','blx'): v[4]+=k/vb
            elif m[0]=='b' and m[:3] not in('bic','bfi','bfc') or m[:2]=='cb': v[3]+=k/vb
    for l in open(sim+'/prof1.miss'):
        p=l.split()
        if int(p[0],16)!=bt: continue
        ad=int(p[1],16)&~1; q=[int(x)/vb for x in p[2:11]]
        if not SA[0]<=ad<=SA[-1]: continue
        v=V[SN[bisect.bisect_right(SA,ad)-1]]; v[5]+=q[0]+q[1]; v[6]+=q[2]+q[3]-q[8]; v[7]+=q[4]; v[8]+=q[8]
    for k in set(V)|set(cyc):
        if k.startswith('f_'): rows.append((k,cyc.get(k,0),V[k] if k in V else [0]*len(F)))
    g=sum(y for _,y,_ in rows)
T=[sum(r[2][i] for r in rows) for i in range(len(F))]; Y=sum(r[1] for r in rows)
def nnls(idx):
    W=[1/(r[1]+200) for r in rows]; A=[[0]*len(idx) for _ in idx]; B=[0]*len(idx)
    for (k,y,v),w in zip(rows,W):
        for i,a_ in enumerate(idx):
            B[i]+=w*y*v[a_]
            for j,b_ in enumerate(idx): A[i][j]+=w*v[a_]*v[b_]
    x=[0]*len(idx)
    for _ in range(20000):
        for i in range(len(idx)):
            if A[i][i]: x[i]=max(0,(B[i]-sum(A[i][j]*x[j] for j in range(len(idx)) if j!=i))/A[i][i])
    return x
for idx in ([0,1,2,3,4,5,6,7,8],[0,5,6,7,8],[0,7,8,6]):
    x=nnls(idx); print('cost, cycles:',', '.join('%s %.2f (%.0f %%)'%(F[i],c,100*c*T[i]/Y) for i,c in zip(idx,x)),'| explained %.0f %%'%(100*sum(c*T[i] for i,c in zip(idx,x))/Y))
print('all: console %.0f k cycles a vblank and scene, simulator %.0f k instructions'%(Y/len(pairs)/1000,T[0]/len(pairs)/1000))
