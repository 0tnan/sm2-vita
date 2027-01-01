"""mix79.py <elf> <sym> <run>... : what kind of instruction the samples of the game's own code (f_X, r_X) fall on, main thread"""
import sys,struct,re,bisect,collections,subprocess,os,pickle
elf,sym=sys.argv[1:3]; runs=sys.argv[3:]
C=collections.Counter()
base=open(os.path.dirname(os.path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
for run in runs:
    sys.argv=['x',run,sym]; exec(base); o=20; n=cnt[0]; raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n])
    for i in range(n): C[(raw[2*i]&~1)-slide]+=1
V=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-'
p=subprocess.Popen([V+'objdump','-d','--no-show-raw-insn','-j','.text',elf],stdout=subprocess.PIPE,text=True)
K=collections.Counter(); N=collections.Counter(); cur=''; tot=0
for l in p.stdout:
    if '\t' not in l:
        m=re.match(r'^[0-9a-f]+ <(.*)>:',l)
        if m: cur=m[1]
        continue
    if not cur.startswith(('f_','r_')): continue
    p1=l.split('\t'); 
    if len(p1)<2 or not re.match(r'^ *[0-9a-f]+:$',p1[0]): continue
    a=int(p1[0].strip(' :\n'),16); k=C.get(a,0)
    op=p1[1]; arg=p1[2] if len(p1)>2 else ''
    if '[r6' in arg: t='state '+('store' if op.startswith(('str','vst')) else 'load')
    elif '[sp' in arg or op.startswith(('push','pop')) or arg.startswith('sp!'): t='stack'
    elif 'r8' in arg.split('@')[0] and op.startswith(('sub','cmp','add')): t='quota'
    elif '#33554432' in arg: t='in RAM?'
    elif op.startswith(('ldr','vld','ldm')): t='other load'
    elif op.startswith(('str','vst','stm')): t='other store'
    elif op.startswith(('bl','blx')) and not op.startswith(('bls','blt','ble')): t='call'
    elif op.startswith('b') and not op.startswith(('bic','bfi','bfc')): t='branch'
    elif op.startswith('v'): t='float'
    else: t='integer'
    K[t]+=k; N[t]+=1; tot+=k
s=sum(N.values())
for t,k in K.most_common(): print('%-12s %5.1f %% of the time  %5.1f %% of the instructions'%(t,100*k/tot,100*N[t]/s))
