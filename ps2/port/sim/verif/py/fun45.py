# fun45.py <run> <elf> <sym> <function> [thread] : the whole function with its samples
import sys,struct,re,bisect,collections,subprocess
run,elf,sym,fn=sys.argv[1:5]; th=sys.argv[5] if len(sys.argv)>5 else 'emu'
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
sys.argv=['x',run,sym]; exec(src)
o=20; T=names.index(th)
for t in range(T): o+=8*cnt[t]
n=cnt[T]; raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n]); c=collections.Counter((raw[2*i]&~1)-slide for i in range(n))
i=next(k for k,(a,s) in enumerate(S) if s.startswith(fn)); lo=S[i][0]; hi=S[i+1][0]
t=subprocess.run([__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn','--start-address=%d'%lo,'--stop-address=%d'%hi,elf],capture_output=True,text=True).stdout
I=[(int(m[1],16),m[2]) for m in re.finditer(r'^\s*([0-9a-f]+):\t(.*)$',t,re.M)]; ad=[a for a,_ in I]; at=collections.Counter()
for a in [x for x in c if lo<=x<hi]: at[bisect.bisect_right(ad,a)-1]+=c[a]
tot=sum(at.values()); print(fn,tot,'samples',hi-lo,'bytes')
for j,(a,l) in enumerate(I): print('%5s %x %s'%(at[j] or '',a,l.replace('\t',' ')[:70]))
