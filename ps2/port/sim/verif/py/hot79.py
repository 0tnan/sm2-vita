"""hot79.py <elf> <sym> <thread> <function> <min %> <run>... : where the samples of one function fall, instruction by instruction"""
import sys,struct,re,bisect,collections,subprocess,os
elf,sym,thread,func,MIN=sys.argv[1:6]; runs=sys.argv[6:]
C=collections.Counter(); tot=0
base=open(os.path.dirname(os.path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
for run in runs:
    sys.argv=['x',run,sym]; exec(base); names=('emu','vif1','gs','vif2','spu'); o=20; T=names.index(thread)
    for t in range(T): o+=8*cnt[t]
    n=cnt[T]; raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n]); tot+=n
    for i in range(n): C[(raw[2*i]&~1)-slide]+=1
at=[a for a,n in S if n==func][0]; end=A[bisect.bisect_right(A,at)]
V=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-'
o=subprocess.run([V+'objdump','-d','--no-show-raw-insn','--start-address=%#x'%at,'--stop-address=%#x'%end,elf],capture_output=True,text=True).stdout
s=sum(C[a] for a in range(at,end)); print('%s: %d samples of %d, %.2f %%'%(func,s,tot,100*s/tot))
for l in o.splitlines():
    m=re.match(r'^\s*([0-9a-f]+):\t(.*)$',l)
    if m: k=C[int(m[1],16)]; print('%6s %s %s'%('%.2f'%(100*k/s) if k and 100*k/s>=float(MIN) else '',m[1],m[2].replace('\t',' ')[:90]))
