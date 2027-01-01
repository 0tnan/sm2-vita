# ops45.py <debug elf> <sym> <run>... : the time of the game's own code, by MIPS instruction and by helper (the debug elf has the same addresses)
import sys,struct,re,bisect,collections,subprocess,glob,os
elf,sym=sys.argv[1:3]; runs=sys.argv[3:]
P=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/ps2/port/'
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
c=collections.Counter(); total=0; msg=0
for run in runs:
    sys.argv=['x',run,sym]; exec(src)
    n=cnt[0]; raw=struct.unpack('<%dI'%(2*n),b[20:20+8*n]); total+=n
    for i in range(n):
        s=name(raw[2*i]&~1)
        if s and re.match(r'f_[0-9A-F]{8}',s): c[(raw[2*i]&~1)-slide]+=1
game=sum(c.values()); print('%d samples of the main core, %.1f %% in the game code'%(total,100*game/total))
V=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-'
A2=sorted(c)
out=subprocess.run([V+'addr2line','-i','-a','-e',elf],input='\n'.join('%x'%a for a in A2),capture_output=True,text=True).stdout.split('\n')
where={}; cur=None
for l in out:
    if l.startswith('0x'): cur=int(l,16); where[cur]=[]
    elif l and cur is not None: where[cur].append(re.sub(r' \(disc.*','',re.sub(r'.*/','',l)))
text={}
def lines(f):
    if f not in text: text[f]=open(P+'gen/'+f).read().split('\n')
    return text[f]
op=collections.Counter(); helper=collections.Counter(); both=collections.Counter(); where2=collections.Counter()
insn=re.compile(r'^\s*/\* ([0-9A-F]{8}) (\S+)')
for a,k in c.items():
    w=where.get(a) or ['?']
    g=[x for x in w if x.startswith('ee_code')]
    if not g or '?' in g[-1]: op['(no line)']+=k; continue
    f,l=g[-1].split(':'); l=int(l); L=lines(f)
    j=l-1; m=None; hops=0
    while j>=0 and hops<60:
        m=insn.match(L[j])
        if m or re.match(r'^L_|^ee_ret ',L[j]): break
        j-=1; hops+=1
    t=L[l-1].strip()
    kind='entry/exit' if not m else m[2]
    # what the line does, when it is not the instruction itself
    if re.match(r's->(gpr|fpr|vf|vi|hi|lo|fcsr)\S* =',t): kind='store a register in the state ('+('64' if '.sd[' in t or '.d[' in t else '32')+')'
    elif re.search(r'^\w+ = .*s->(gpr|fpr|vf|vi)',t) and not re.match(r'(l|s)[bhwdq]',kind) and re.match(r'^[rf]\d+ = \(?(int64_t|)\)?\(?s->\w+\[\d+\][^+]*;$',t): kind='load a register from the state'
    elif t.startswith('ee_ret r = '): kind='call'
    elif 'return EE_RET' in t: kind='return'
    elif t.startswith('EE_') or t.startswith('q ='): kind='book-keeping'
    op[kind]+=k
    h=[x for x in w if not x.startswith('ee_code')]
    helper[h[0] if h else 'in the line']+=k
    both[(kind,h[0] if h else '-')]+=k
print('by instruction:'); 
for x,k in op.most_common(64): print('  %5.2f %%  %s'%(100*k/game,x))
print('by line of the headers:')
for x,k in helper.most_common(40): print('  %5.2f %%  %s'%(100*k/game,x))
