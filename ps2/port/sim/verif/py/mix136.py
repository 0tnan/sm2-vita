# mix136.py <run> <sym> <elf> : what kinds of instructions the game's thread is seen on, in the translated code. Each sample counts for its neighbours (4 before, 4 after), since the place seen slips a little
import sys,struct,re,bisect,collections,subprocess
d,sym,elf=sys.argv[1:4]; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; log=open(d+'/log.txt',errors='replace').read()
slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo; ms=float(re.search(r'\[FIXED\].*? s: ([\d.]+) ms',log)[1])
b=open(d+'/profil.bin','rb').read(); n=struct.unpack('<5I',b[:20])[0]; c=collections.Counter()
for i in range(n): c[(struct.unpack_from('<I',b,20+8*i)[0]&~1)-slide]+=1
g={}
for a,v in c.items():
    k=bisect.bisect_right(A,a)-1
    if k>=0 and re.match(r'f_[0-9A-F]{8}',S[k][1]): g[a]=v
tot=sum(g.values())
lo,hi=min(g),max(g)+4
txt=subprocess.run(['../../tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn','--start-address=0x%x'%(lo-32),'--stop-address=0x%x'%(hi+32),elf],capture_output=True,text=True).stdout
I=[]
for l in txt.split('\n'):
    m=re.match(r'\s*([0-9a-f]+):\t(\S+)\s*(.*)',l)
    if m: I.append((int(m[1],16),m[2],m[3]))
P=[x[0] for x in I]
def kind(o,r):
    o=o.split('.')[0] if not o.startswith('v') else o
    if re.match(r'vmin|vmax',o): return 'clamp of numbers (vmin, vmax)'
    if re.match(r'vld|vst|vldr|vstr|vpush|vpop|vldm|vstm',o): return 'load/store of vectors and floats'
    if re.match(r'vmov|vdup|vmrs|vmsr',o): return 'moves between registers (vmov, vdup)'
    if re.match(r'v(and|orr|bic|bsl|bit|bif|tst|ceq|cgt|cge|clt|cle|shr|shl|sra|sli|sri|ext|zip|uzp|trn|rev|eor|mvn|orn|cmp)',o): return 'bits and tests of vectors (flags)'
    if o.startswith('v'): return 'calculation of floats'
    if re.match(r'ldr|ldm|pop',o): return 'load, '+('state of the PS2' if '[r6' in r else 'own stack' if '[sp' in r or o.startswith('pop') else 'memory of the game or other')
    if re.match(r'str|stm|push',o): return 'store, '+('state of the PS2' if '[r6' in r else 'own stack' if '[sp' in r or o.startswith('push') else 'memory of the game or other')
    if re.match(r'b$|b(eq|ne|cs|cc|hi|ls|ge|lt|gt|le|mi|pl|l|lx|x)$|cbz|cbnz|tb[bh]',o): return 'branch or call'
    if re.match(r'it',o): return 'it'
    if o in ('asr','asrs') or o.startswith('mov') and 'asr #31' in r or 'asr #31' in r: return 'upper half of the 64 bits (asr #31)'
    if re.match(r'movw|movt',o) or o=='mov' and '#' in r: return 'constant'
    if re.match(r'sub',o) and re.match(r'r8, (r8, )?#',r): return 'count of the ticks (r8)'
    if re.match(r'cmp|cmn|tst',o): return 'comparison'
    return 'integer calculation'
w=collections.Counter()
for a,v in g.items():
    k=bisect.bisect_right(P,a)-1
    J=range(max(0,k-4),min(len(I),k+5))
    for j in J: w[kind(I[j][1],I[j][2])]+=v/len(J)
print('game code: %.1f ms of an image of %.1f'%(ms*tot/n,ms))
for k,v in w.most_common(): print('%5.1f %%  %5.2f ms  %s'%(100*v/tot,ms*v/n,k))
