"""attr38.py <run dir> <elf with lines> <sym> : what the ARM instructions of the translated game code are for: by kind of source line"""
import sys,struct,bisect,os,re,collections,subprocess
H=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/ps2/port/sim/'; PORT=H+'../'
sys.path.insert(0,H+"../../../.venv/lib/python3.13/site-packages"); sys.path.insert(0,H+"../../vu")
import capstone; from a9run import classify,COST
R=sys.argv[1]; syms={}
for l in open(sys.argv[3],errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': syms[int(p[0],16)&~1]=p[2]
A=sorted(syms); md=capstone.Cs(capstone.CS_ARCH_ARM,capstone.CS_MODE_THUMB)
MISS={}
for l in open(R+'/prof1.miss'):
    p=l.split(); MISS[int(p[0],16),int(p[1],16)]=[int(x) for x in p[2:]]
d=open(R+'/prof1.bin','rb').read(); vb,th=struct.unpack_from('<2I',d,0); o=8; T=[]
for _ in range(th):
    tid,n=struct.unpack_from('<2I',d,o); o+=8; B=[]
    for _ in range(n):
        a,sz,cnt=struct.unpack_from('<3I',d,o); code=d[o+12:o+12+(sz&~1)]; o+=12+(sz&~1)
        if a>=0xE0000000: continue
        i=bisect.bisect_right(A,a)-1
        if i<0 or not re.match(r'f_[0-9A-F]{8}',syms[A[i]]): continue
        B.append((a,cnt,code,MISS.get((tid,a),[0]*9)))
    if len(B)>len(T): T=B
I={}; # address -> [count, cost, bytes, data miss, code miss]
for a,cnt,code,m in T:
    ins=list(md.disasm(code,a)); 
    if not ins: continue
    lo=sum(COST[classify(i)][0] for i in ins); hi=sum(COST[classify(i)][1] for i in ins); f=(lo+min(hi,3*lo))/2/max(lo,1e-9)
    mem=[i for i in ins if i.mnemonic.startswith(('ldr','str','ldm','stm','vld','vst','push','pop','ldrd','strd'))] or ins
    dm=m[0]*22+m[1]*11+(m[2]-m[8])*95+m[3]*45+m[5]*25; cm=m[4]*22+m[8]*95
    for i in ins:
        r=I.setdefault(i.address,[0,0.,i.size,0.,0.,i.mnemonic]); r[0]+=cnt; r[1]+=COST[classify(i)][0]*f*cnt; r[4]+=cm*i.size/sum(x.size for x in ins)
    for i in mem: I[i.address][3]+=dm/len(mem)
ad=sorted(I); p=subprocess.run([H+'../../../tools/vitasdk/bin/arm-vita-eabi-addr2line','-a','-i','-e',sys.argv[2]],input='\n'.join('%x'%a for a in ad),capture_output=True,text=True)
src={}; W={}; cur=None
for l in p.stdout.split('\n'):
    if l.startswith('0x') and ':' not in l: cur=int(l,16); W[cur]=[]
    elif ':' in l and cur is not None:
        f,n=l.split(' ')[0].rsplit(':',1); W[cur].append((f,int(n) if n.isdigit() else 0))
def lines(f):
    if f not in src:
        g=f if os.path.isabs(f) else PORT+f
        t=open(g).read().split('\n') if os.path.exists(g) else []
        own=[]; name='?'; op='head'; 
        for l in t:
            m=re.match(r'EE_INLINE .*?(\w+)\(',l); name=m[1] if m else name
            m=re.match(r'\s*/\* [0-9A-F]{8} (\S+)',l); op=m[1] if m else op
            own.append((l.strip(),name,op))
        src[f]=own
    return src[f]
DETAIL=len(sys.argv)>5
def kind(ch):
    if not ch: return '?'
    f,n=ch[0]; L=lines(f); inl=''
    if not f.endswith('.c'): inl=L[n-1][1] if 0<n<=len(L) else 'header'
    f,n=ch[-1]; L=lines(f)
    if not 0<n<=len(L): return 'line 0'
    l,_,op=L[n-1]
    if inl=='ee_cl': return 'clamp of a float (ee_cl)'
    if inl in('ee_vclamp4','ee_vflags4') : return inl
    if inl.startswith('ee_v'): return 'vu0 '+op
    if l.startswith('q -=') or 'q -= ' in l: return 'quota'
    m=re.match(r's->(gpr|fpr|hi|lo|fcsr|fpacc)(?:\[(\d+)\])?\S* = (\(int64_t\)\(int32_t\))?',l)
    if m:
        if not DETAIL: return 'registers put back in the state'
        w='?'
        for x in range(n,min(n+60,len(L))):
            y=L[x][0]
            if y.startswith('ee_ret r = ') : w='call'; break
            if 'ee_bail' in y: w='bail'; break
            if y.startswith('return'): w='return'; break
            if y.startswith('goto'): w='goto'; break
            if y.startswith('L_'): w='fall'; break
        k='gpr' if m[1]=='gpr' else m[1]
        g=int(m[2]) if m[2] else 0
        c='ra' if g==31 else 'sp' if g==29 else 'a0-a3' if 4<=g<=7 else 't/v' if g<16 or g in(24,25) else 's0-s7,fp'
        if k=='fpr': c='f12-19' if 12<=g<20 else 'f20+' if g>=20 else 'f0-11'
        return 'put back: %s %s%s, %s'%(k,c,' narrow' if m[3] else '',w)
    if re.match(r'[rf]\d+ = (ee_f\()?s->',l): return 'registers taken from the state'
    if l.startswith('ee_ret r = '): return 'call itself'
    if '(uint32_t)r != ' in l or l.startswith('q = (int32_t)(r >> 32)'): return 'check after a call'
    if re.match(r'r31 = 0x',l): return 'return address'
    if re.match(r'h\d+ = ee_rb',l) or 'EE_IN_RAM' in l and l.startswith('if'): return 'shared pointer: test'
    if re.match(r'h\d+ = ',l): return 'shared pointer: moved'
    if 'EE_PAGE' in l or 'ee_bail' in l or '= (char*)(p' in l: return 'bail, page'
    if l.startswith(('case','switch','default','if(__builtin_expect(at')): return 'resume switch'
    if l.startswith(('ee_ret f_','{','}','float f','int64_t r','char *','return')) : return 'function: entry, return'
    return 'mips '+op+(' ('+inl+')' if inl else '')
K=collections.defaultdict(lambda:[0]*5)
for a in ad:
    r=I[a]; k=K[kind(W.get(a))]
    k[0]+=r[0]; k[1]+=r[1]; k[2]+=r[2]; k[3]+=r[3]; k[4]+=r[4]
S=[sum(k[i] for k in K.values()) for i in range(5)]
print('game code: %.3f M instructions, issue %.3f, data %.3f, code %.3f M cycles per vblank; %d KB touched'%(S[0]/vb/1e6,S[1]/vb/1e6,S[3]/vb/1e6,S[4]/vb/1e6,S[2]//1024))
print('%-44s %6s %6s %6s %6s %6s %6s'%('','instr%','issue%','size%','data%','code%','all%')); tot=S[1]+S[3]+S[4]
for k,v in sorted(K.items(),key=lambda x:-(x[1][1]+x[1][3]+x[1][4]))[:int(sys.argv[4]) if len(sys.argv)>4 else 60]:
    print('%-44s '%k[:44]+' '.join('%6.2f'%(100*v[i]/S[i]) for i in range(5))+' %6.2f'%(100*(v[1]+v[3]+v[4])/tot))

print()
for want in ('put back: gpr t/v narrow, bail','put back: gpr s0-s7,fp narrow, bail','put back: gpr a0-a3 narrow, bail','function: entry, return','put back: gpr a0-a3 narrow, call','check after a call','line 0'):
    C=collections.Counter(); tot=0
    for a in ad:
        if kind(W.get(a))==want: C[I[a][5]]+=I[a][0]; tot+=I[a][0]
    print(want,round(tot/vb),[(m,round(100*c/tot)) for m,c in C.most_common(9)])
    X=sorted((a for a in ad if kind(W.get(a))==want),key=lambda a:-I[a][0])[:5]; print('   ',['%x x%d %s'%(a,I[a][0]//vb,W[a][-1][0].split('/')[-1]+':%d'%W[a][-1][1]) for a in X])
