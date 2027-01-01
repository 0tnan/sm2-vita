# kind45.py <elf> <sym> <run>... : what the instructions of the game's code are (weighted by the samples), and the static mix
import sys,struct,re,bisect,collections,subprocess
elf,sym=sys.argv[1:3]; runs=sys.argv[3:]
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
c=collections.Counter()
for run in runs:
    sys.argv=['x',run,sym]; exec(src); n=cnt[0]; raw=struct.unpack('<%dI'%(2*n),b[20:20+8*n])
    for i in range(n):
        s=name(raw[2*i]&~1)
        if s and re.match(r'f_[0-9A-F]{8}',s): c[(raw[2*i]&~1)-slide]+=1
fn=collections.Counter()
for a,k in c.items(): fn[bisect.bisect_right(A,a)-1]+=k
def kind(l):
    op=l.split('\t')[0]; arg=l[len(op):]
    if op.startswith(('push','pop','stmdb','vpush','vpop','ldmia.w\tsp!')) or 'sp!' in arg: return 'saves of a function (push, pop)'
    m=re.search(r'\[(\w+)',arg)
    ld=re.match(r'v?(ldr|ld1|ldm|ldrd)',op); st=re.match(r'v?(str|st1|stm|strd)',op)
    if (ld or st) and ('[sp' in arg): return 'stack: '+('load' if ld else 'store')
    if (ld or st) and re.search(r'\[(r4|r5|r6|r7|r8|sl|fp|r0), #(\d+)\]',arg) : return 'load, other' if ld else 'store, other'
    if ld or st: return 'load, other' if ld else 'store, other'
    if re.match(r'(b|bl|cbz|cbnz|bx|blx)',op) and not op.startswith(('bic','bfi','bfc')): return 'branch'
    if op.startswith('cmp') and ('33554432' in arg or '0x2000000' in arg): return 'is it in RAM?'
    if op.startswith('v'): return 'VFP, NEON'
    if op.startswith(('asr','asrs')) and '#31' in arg: return 'sign extension'
    if op.startswith(('mov','movs')) and not op.startswith(('movw','movt')): return 'mov'
    if op.startswith(('movw','movt')): return 'constants'
    return 'integer'
W=collections.Counter(); St=collections.Counter(); tot=0
for f,k in fn.most_common(500):
    lo,hi=A[f],A[f+1]
    t=subprocess.run([__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn','--start-address=%d'%lo,'--stop-address=%d'%hi,elf],capture_output=True,text=True).stdout
    I=[(int(m[1],16),m[2]) for m in re.finditer(r'^\s*([0-9a-f]+):\t(.*)$',t,re.M)]; ad=[a for a,_ in I]
    for a in [x for x in c if lo<=x<hi]:
        j=bisect.bisect_right(ad,a)-1; W[kind(I[j][1])]+=c[a]; tot+=c[a]
print(tot,'samples'); 
for x,k in W.most_common(): print('  %5.1f %%  %s'%(100*k/tot,x))
