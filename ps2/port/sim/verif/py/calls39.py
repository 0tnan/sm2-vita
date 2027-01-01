"""calls39.py <run dir> <sym> [n]: main thread outside the game's code: entries per vblank, cycles per entry, hottest IOP blocks"""
import sys,struct,bisect,re,collections
H=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/ps2/port/sim/'
sys.path.insert(0,H+"../../../.venv/lib/python3.13/site-packages"); sys.path.insert(0,H+"../../vu")
import capstone; from a9run import classify,COST
R=sys.argv[1]; N=int(sys.argv[3]) if len(sys.argv)>3 else 45; syms={}
for l in open(sys.argv[2],errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': syms[int(p[0],16)&~1]=p[2]
A=sorted(syms); md={t:capstone.Cs(capstone.CS_ARCH_ARM,capstone.CS_MODE_THUMB if t else capstone.CS_MODE_ARM) for t in (0,1)}
MISS={}
for l in open(R+'/prof1.miss'):
    p=l.split(); MISS[int(p[0],16),int(p[1],16)]=[int(x) for x in p[2:]]
d=open(R+'/prof1.bin','rb').read(); vb,th=struct.unpack_from('<2I',d,0); o=8; T=[]
for _ in range(th):
    tid,n=struct.unpack_from('<2I',d,o); o+=8; F=collections.defaultdict(lambda:[0,0,0]); game=0
    for _ in range(n):
        a,sz,cnt=struct.unpack_from('<3I',d,o); code=d[o+12:o+12+(sz&~1)]; o+=12+(sz&~1)
        ins=list(md[sz&1].disasm(code,a)); lo=sum(COST[classify(i)][0] for i in ins); hi=sum(COST[classify(i)][1] for i in ins)
        i=bisect.bisect_right(A,a)-1; nm=syms[A[i]] if a<0xE0000000 and i>=0 else 'JIT'
        m=MISS.get((tid,a),[0]*9); c=(lo+min(hi,3*lo))/2*cnt+m[0]*22+m[1]*11+(m[2]-m[8])*95+m[3]*45+m[4]*22+m[8]*95+m[5]*25+m[6]*120+m[7]*6
        f=F[nm]; f[1]+=len(ins)*cnt; f[2]+=c
        if nm!='JIT' and a==A[i]: f[0]+=cnt
        if re.match('f_[0-9A-F]{8}',nm): game+=cnt
    T.append((game,F))
F=max(T,key=lambda x:x[0])[1]
def show(L,n):
    for g,r in L[:n]: print('%-58s %8.1f calls %7.0f instr %7.0f cycles %6.0f per call'%(g[:58],r[0]/vb,r[1]/vb,r[2]/vb,r[2]/max(r[0],1)))
L=sorted(F.items(),key=lambda x:-x[1][2]); I=[x for x in L if re.match('b_[0-9A-F]{8}',x[0])]; O=[x for x in L if not re.match('(b|f)_[0-9A-F]{8}|ee_',x[0])]
print('outside the game: %.0f cycles per vblank'%(sum(r[2] for _,r in O)/vb)); show(O,N)
print('IOP blocks: %.0f cycles, %.0f blocks per vblank'%(sum(r[2] for _,r in I)/vb,sum(r[0] for _,r in I)/vb)); show(sorted(I,key=lambda x:-x[1][0]),N)
