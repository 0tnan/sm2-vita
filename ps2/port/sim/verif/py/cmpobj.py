# cmpobj.py <old.o> <new.o> [function] : size and mix of instructions, hot part only
import sys,re,subprocess,collections
def load(p):
    t=subprocess.run([__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn',p],capture_output=True,text=True).stdout
    F={}; cur=None
    for l in t.split('\n'):
        m=re.match(r'^[0-9a-f]+ <(\S+)>:',l)
        if m: cur=F.setdefault(m[1],[]); continue
        m=re.match(r'^\s*[0-9a-f]+:\t(.*)$',l)
        if m and cur is not None: cur.append(m[1])
    return F
def mix(L):
    c=collections.Counter()
    for l in L:
        c['all']+=1
        if re.search(r'\[sp',l): c['stack']+=1
        elif re.match(r'(stmdb|push|vpush|pop|vpop|ldmia)',l) and 'sp' in l: c['saves']+=1
        elif re.match(r'v?(ldr|ld1|ldm)',l): c['load']+=1
        elif re.match(r'v?(str|st1|stm)',l): c['store']+=1
        elif re.match(r'mov(s|\.w)?\t(r|s|f|i|l)\w+, (r|s|f|i|l)\w+',l): c['mov']+=1
        elif re.match(r'bl\t',l): c['call']+=1
    return c
a,b=load(sys.argv[1]),load(sys.argv[2])
A=collections.Counter(); B=collections.Counter()
for f in a:
    if len(sys.argv)>3 and not f.startswith(sys.argv[3]): continue
    A+=mix(a[f]); B+=mix(b.get(f,[]))
for k in A: print('%-6s %7d -> %7d  %+.1f %%'%(k,A[k],B[k],100*(B[k]-A[k])/A[k]))
