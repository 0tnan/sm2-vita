# stall45.py <run> <elf> [sym] : in the translated code, which instructions the samples fall on
import sys,struct,re,bisect,collections,subprocess
sys.argv=[sys.argv[0],sys.argv[1],sys.argv[3] if len(sys.argv)>3 else __import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/ps2/port/sim/sym.txt']+[sys.argv[2]]
elf=sys.argv.pop()
exec(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0].replace("only=","only0="))
n=cnt[0]; raw=struct.unpack('<%dI'%(2*n),b[20:20+8*n])
c=collections.Counter()
for i in range(n):
    s=name(raw[2*i]&~1)
    if s and re.match(r'f_[0-9A-F]{8}',s): c[(raw[2*i]&~1)-slide]+=1
tot=sum(c.values()); print('samples in the game code',tot,'of',n,'distinct places',len(c))
line=collections.Counter()
for a,k in c.items(): line[(a&31)//2]+=k
print('place in the line of 32 bytes (halfwords):',' '.join('%d:%.1f'%(k,100*v/tot) for k,v in sorted(line.items())))
fn=collections.Counter()
for a,k in c.items(): fn[bisect.bisect_right(A,a)-1]+=k
tops=[S[f] for f,_ in fn.most_common(400)]
dis={}
def disas(lo,hi):
    o=subprocess.run([__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn','--start-address=%d'%lo,'--stop-address=%d'%hi,elf],capture_output=True,text=True).stdout
    L=[]
    for l in o.splitlines():
        m=re.match(r'\s*([0-9a-f]+):\t(.*)',l)
        if m: L.append((int(m[1],16),m[2]))
    return L
kind=collections.Counter(); where=collections.Counter(); first=0; seen=0; ex=collections.defaultdict(list)
for f,k in fn.most_common(160):
    lo=A[f]; hi=A[f+1] if f+1<len(A) else lo+4096
    L=disas(lo,hi); ad=[a for a,_ in L]
    for a in [x for x in c if lo<=x<hi]:
        j=bisect.bisect_right(ad,a)-1
        if j<0: continue
        w=c[a]; seen+=w
        cur=L[j][1].split('\t'); prev=L[j-1][1].split('\t') if j else ['entry']
        g=lambda op: 'load' if re.match(r'(ldr|ldm|ldrd|pop|vldr|vldm|vld1|ldrb|ldrh|ldrs)',op) else 'store' if re.match(r'(str|stm|push|vstr|vstm|vst1)',op) else 'fp/neon' if op.startswith('v') else 'branch' if re.match(r'(b|bl|blx|bx|cbz|cbnz|tbb)(\.|$|[a-z]{2}(\.|$))',op) else 'other'
        new=(a&~31)!=(ad[j-1]&~31) if j else True
        kind[g(cur[0])]+=w
        where['new line' if new else 'same line']+=w
        where[('new line, ' if new else 'same line, ')+'at '+g(cur[0])+' after '+(g(prev[0]) if j else 'entry')]+=w
print('of',seen,'samples looked at:'); print('  at:',' '.join('%s %.1f'%(k,100*v/seen) for k,v in kind.most_common()))
for k,v in where.most_common(16): print('  %5.1f %%  %s'%(100*v/seen,k))
