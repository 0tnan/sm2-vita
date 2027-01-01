# state45.py <elf> <sym> <run>... : time spent in accesses to ee_state, by kind of register (weighted by the samples)
import sys,struct,re,bisect,collections,subprocess
elf,sym=sys.argv[1:3]; runs=sys.argv[3:]
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
c=collections.Counter()
for run in runs:
    sys.argv=['x',run,sym]; exec(src); n=cnt[0]; raw=struct.unpack('<%dI'%(2*n),b[20:20+8*n])
    for i in range(n):
        s=name(raw[2*i]&~1)
        if s and re.match(r'f_[0-9A-F]{8}',s): c[(raw[2*i]&~1)-slide]+=1
game=sum(c.values())
t=subprocess.run([__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn','-j','.text',elf],capture_output=True,text=True).stdout
W=collections.Counter(); N=collections.Counter(); base='r0'; fn=False; seq=0
pend=[] # several functions share an address range: samples go to the instruction that holds them
SR=set(range(16,24))|{30}
def reg(off):
    if off<512:
        i=off//16; half='hi' if off%16>=4 else 'lo'
        k='s0-s7,fp' if i in SR else 'sp' if i==29 else 'ra' if i==31 else 'gp' if i==28 else 'v,a,t'
        return k,half
    if off<1536: return 'other(%d)'%(off//128*128),''
    return 'far',''
for l in t.split('\n'):
    m=re.match(r'^([0-9a-f]+) <(\S+)>:',l)
    if m: fn=m[2].startswith('f_'); base='r0'; seq=0; saved={'r0'}; continue
    if not fn: continue
    m=re.match(r'^\s*([0-9a-f]+):\t(.*)$',l)
    if not m: continue
    a=int(m[1],16); ins=m[2]; seq+=1
    k=c.get(a,0)+c.get(a+2,0)*0
    mm=re.match(r'mov\s+(r\d+|sl|fp|lr|ip), r0$',ins.split('@')[0].strip().replace('\t',' '))
    if mm and seq<40 and base=='r0': base=mm[1]
    if not k: continue
    mm=re.search(r'\[(\w+)(?:, #(\d+))?\]',ins); op=ins.split('\t')[0]
    ld=re.match(r'v?ld',op); st=re.match(r'v?st',op)
    if mm and (ld or st) and mm[1] in (base,'r0' if seq<40 else base):
        kind,half=reg(int(mm[2] or 0))
        if op.startswith(('ldrd','strd','vldr','vstr')) and int(mm[2] or 0)<512: half='both'
        W[('load ' if ld else 'store ')+kind+' '+half]+=k
    elif re.match(r'asrs?',op) and '#31' in ins: W['asr #31']+=k
    elif re.match(r'cmp',op) and 'asr #31' in ins: W['cmp asr #31']+=k
    elif mm and (ld or st) and mm[1]=='sp': W['stack']+=k
s=0
for x,k in sorted(W.items(),key=lambda z:-z[1])[:34]: print('  %5.2f %%  %s'%(100*k/game,x))
print('state in all: %.1f %%, stack %.1f %%, sign %.1f %%'%(100*sum(k for x,k in W.items() if x[:4] in('load','stor'))/game,100*W['stack']/game,100*(W['asr #31']+W['cmp asr #31'])/game))
