# line45.py <run> <elf> <sym> <thread> [n functions] [min % per line] : the hot source lines and instructions of a thread, on the console
import sys,struct,re,bisect,collections,subprocess
run,elf,sym,thread=sys.argv[1:5]; N=int(sys.argv[5]) if len(sys.argv)>5 else 12; MIN=float(sys.argv[6]) if len(sys.argv)>6 else 0.25
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
sys.argv=['x',run,sym]; exec(src)
names=('emu','vif1','gs','vif2','spu'); o=20; T=names.index(thread)
for t in range(T): o+=8*cnt[t]
n=cnt[T]; raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n])
c=collections.Counter((raw[2*i]&~1)-slide for i in range(n) if name(raw[2*i]&~1))
fn=collections.Counter()
for a,k in c.items(): fn[bisect.bisect_right(A,a)-1]+=k
V=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-'
addrs=sorted(c)
out=subprocess.run([V+'addr2line','-e',elf]+['%x'%a for a in addrs],capture_output=True,text=True).stdout.split('\n')
line=collections.Counter()
for a,l in zip(addrs,out): line[(bisect.bisect_right(A,a)-1,re.sub(r'.*/','',l))]+=c[a]
print(n,'samples')
for f,k in fn.most_common(N):
    print('\n== %5.2f %%  %s'%(100*k/n,S[f][1][:140]))
    L=[(v,l) for (g,l),v in line.items() if g==f]; L.sort(reverse=True)
    if any(not l.startswith('??') for _,l in L[:3]): print('   lines:',' '.join('%s:%.2f'%(l,100*v/n) for v,l in L[:14]))
    lo=A[f]; hi=A[f+1]
    t=subprocess.run([V+'objdump','-d','--no-show-raw-insn','--start-address=%d'%lo,'--stop-address=%d'%hi,elf],capture_output=True,text=True).stdout
    I=[(int(m[1],16),m[2]) for m in re.finditer(r'^\s*([0-9a-f]+):\t(.*)$',t,re.M)]
    ad=[a for a,_ in I]; at=collections.Counter()
    for a in [x for x in c if lo<=x<hi]: at[bisect.bisect_right(ad,a)-1]+=c[a]
    for j,v in sorted(at.items()):
        if 100*v/n>=MIN: print('   %5.2f  %x: %-46s | before: %s ; %s'%(100*v/n,I[j][0],I[j][1].replace('\t',' ')[:46],I[j-2][1].replace('\t',' ')[:38] if j>1 else '',I[j-1][1].replace('\t',' ')[:38] if j else ''))
