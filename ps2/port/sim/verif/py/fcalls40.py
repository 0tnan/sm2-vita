"""fcalls40.py <run dir> <sym> n : game functions by number of calls a vblank: instructions and cycles a call"""
import sys,struct,bisect,re,collections
H=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/ps2/port/sim/'
sys.path.insert(0,H+"../../../.venv/lib/python3.13/site-packages"); sys.path.insert(0,H+"../../vu")
import capstone; from a9run import classify,COST
R=sys.argv[1]; syms={}
for l in open(sys.argv[2],errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': syms[int(p[0],16)&~1]=p[2]
A=sorted(syms); md=capstone.Cs(capstone.CS_ARCH_ARM,capstone.CS_MODE_THUMB); MISS={}
for l in open(R+'/prof1.miss'):
    p=l.split(); MISS[int(p[0],16),int(p[1],16)]=[int(x) for x in p[2:]]
d=open(R+'/prof1.bin','rb').read(); vb,th=struct.unpack_from('<2I',d,0); o=8; best=None
for _ in range(th):
    tid,n=struct.unpack_from('<2I',d,o); o+=8; F=collections.defaultdict(lambda:[0,0,0.,0.,0])
    for _ in range(n):
        a,sz,cnt=struct.unpack_from('<3I',d,o); code=d[o+12:o+12+(sz&~1)]; o+=12+(sz&~1)
        if a>=0xE0000000: continue
        i=bisect.bisect_right(A,a)-1
        if i<0 or not re.match(r'f_[0-9A-F]{8}',syms[A[i]]): continue
        ins=list(md.disasm(code,a)); lo=sum(COST[classify(x)][0] for x in ins); hi=sum(COST[classify(x)][1] for x in ins); m=MISS.get((tid,a),[0]*9); f=F[A[i]]
        if a==A[i]: f[0]+=cnt
        f[1]+=len(ins)*cnt; f[2]+=(lo+min(hi,3*lo))/2*cnt; f[3]+=m[0]*22+m[1]*11+m[2]*95+m[3]*45+m[4]*22+m[5]*25; f[4]+=(sz&~1)
    if best is None or len(F)>len(best): best=F
F=best; tot=sum(f[0] for f in F.values())/vb; cyc=sum(f[2]+f[3] for f in F.values())/vb; print('%d functions, %.0f calls and %.2f M cycles per vblank'%(len(F),tot,cyc/1e6)); acc=0; ac=0
for a,f in sorted(F.items(),key=lambda x:-x[1][0])[:int(sys.argv[3])]:
    c=f[0]/vb; acc+=c; ac+=(f[2]+f[3])/vb
    print('%s %7.1f calls (%4.1f %%, in all %4.1f %%)  %5.0f instr %6.0f cycles a call, %5d bytes run, %.3f M (in all %.2f)'%(syms[a],c,100*c/tot,100*acc/tot,f[1]/max(f[0],1),(f[2]+f[3])/max(f[0],1),f[4],(f[2]+f[3])/vb/1e6,ac/1e6))
b=collections.Counter()
for a,f in F.items():
    k=f[1]/max(f[0],1); b[20 if k<20 else 40 if k<40 else 80 if k<80 else 160 if k<160 else 320 if k<320 else 9999]+=f[0]/vb
print('calls by instructions a call, up to:',sorted((k,round(v)) for k,v in b.items()))
