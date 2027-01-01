# src45.py <run> <elf> <sym> <thread> [n] : the hot source lines of a thread (inlined code at its own line), and who calls the divisions and copies
import sys,struct,re,bisect,collections,subprocess
run,elf,sym,thread=sys.argv[1:5]; N=int(sys.argv[5]) if len(sys.argv)>5 else 60
src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]
NN=N; sys.argv=["x",run,sym]; exec(src); N=NN
ms=float(re.findall(r'the longest one [\d.]+ of ([\d.]+)',log)[-1])
o=20; T=names.index(thread)
for t in range(T): o+=8*cnt[t]
n=cnt[T]; raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n])
V=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-'
def lines(addrs):
    out=subprocess.run([V+'addr2line','-e',elf],input='\n'.join('%x'%a for a in addrs),capture_output=True,text=True).stdout.split('\n')
    return {a:re.sub(r' \(disc.*','',re.sub(r'.*/','',l)) for a,l in zip(addrs,out)}
c=collections.Counter(); div=collections.Counter()
for i in range(n):
    p,l=(raw[2*i]&~1),(raw[2*i+1]&~1); s=name(p)
    if not s: continue
    c[p-slide]+=1
    if re.match(r'__(aeabi_)?u?(i|l)?div|memcpy|memset|memmove|__udiv|__aeabi',s) and name(l): div[l-slide]+=1
L=lines(sorted(c)); by=collections.Counter()
for a,k in c.items(): by[(name(a+slide)[:40],L[a])]+=k
for (f,l),k in by.most_common(N): print('  %5.2f %% %5.2f ms  %-28s %s'%(100*k/n,ms*k/n,l,f))
L=lines(sorted(div)); by=collections.Counter()
for a,k in div.items(): by[L[a]+' '+name(a+slide)[:50]]+=k
print('divisions and copies, by caller:'); 
for l,k in by.most_common(14): print('  %5.2f %%  %s'%(100*k/n,l))
