# align.py <old.elf> <new.elf>: the NEON accesses that demand 16 or 32 bytes of alignment (:128, :256), what is new in the second.
# The console stops on an address that is not aligned, the simulator does not see it. The stack is only aligned on 8.
import sys,re,subprocess,collections
O=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-objdump'
def read(f):
    p=subprocess.Popen([O,'-d','--no-show-raw-insn',f],stdout=subprocess.PIPE,text=True); name=''; C=collections.defaultdict(list); sp=set()
    for l in p.stdout:
        if l[0]!=' ' and l.endswith('>:\n'): name=l.split('<',1)[1][:-3]; sp=set(['sp']); real=False; continue
        t=l.split('\t')
        if len(t)<3: continue
        op,a=t[1].strip(),t[2].split('@')[0].strip()
        m=re.search(r'\[(\w+) :(128|256)\]',a)
        if m: C[name].append((t[0].strip(' :'),op,a,m[1] in sp and not real)); continue
        if re.match(r'bfc|bic',op) and a.startswith('sp'): real=True
        r=a.split(',')
        if re.match(r'(add|sub|mov)(s|w|\.w)?(\.w)?$',op) and len(r)>1:
            if len(r)>1 and any(x.strip() in sp for x in r[1:]): sp.add(r[0].strip())
            else: sp.discard(r[0].strip())
        elif re.match(r'ldr|mov|v?ldm|pop|orr|and|lsl|ubfx',op): sp.discard(r[0].strip())
    return C
a,b=read(sys.argv[1]),read(sys.argv[2]); n=0
for f in b:
    old=len(a.get(f,[])); s=[x for x in b[f] if x[3]]
    if len(b[f])>old: print('more than before:',f,old,'->',len(b[f])); n+=1
    if s: print('ON THE STACK:',f,s[:3]); n+=1
print(n,'to look at;',sum(map(len,b.values())),'accesses in all')
