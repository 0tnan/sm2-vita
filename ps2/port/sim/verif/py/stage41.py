import re,sys
B=[];c=None
for l in open(sys.argv[1],errors='replace'):
    m=re.search(r'\[STAT\] speed ([\d.]+) vblank/s, ([\d.]+) images/s.*?(\d+) vertices',l)
    if m: c={'ips':float(m[2]),'v':int(m[3])}; B.append(c)
    if c is None: continue
    m=re.search(r'longest time without a new image: (\d+) ms',l)
    if m: c['long']=int(m[1])
    m=re.search(r'cores: emu (\d+) %: other (\d+) EE (\d+) IOP (\d+).*?\| vif1 (\d+) %.*?\| gs (\d+) %.*?\| vif2 (\d+) %',l)
    if m: c.update(emu=int(m[1]),ee=int(m[3]),iop=int(m[4]),gs=int(m[6]))
    m=re.search(r'first ([\d.]+) ms, second ([\d.]+) ms',l)
    if m: c.update(h1=float(m[1]),h2=float(m[2]))
G=[b for b in B if b['v']>=40000 and 'h1' in b and 'emu' in b]
def show(n,g):
    a=lambda f:sum(f(b) for b in g)/len(g)
    print('%-22s n=%3d  %.1f images/s = %.1f ms | emu %.1f (EE %.1f IOP %.1f) gs %.1f geometry %.1f %.1f'%(n,len(g),a(lambda b:b['ips']),a(lambda b:1000/b['ips']),a(lambda b:10*b['emu']/b['ips']),a(lambda b:10*b['ee']/b['ips']),a(lambda b:10*b['iop']/b['ips']),a(lambda b:10*b['gs']/b['ips']),a(lambda b:b['h1']),a(lambda b:b['h2'])))
show('all',G); G.sort(key=lambda b:b['ips']); q=len(G)//4
show('slowest quarter',G[:q]); show('fastest quarter',G[-q:])
for lim in (40,50):
    print('every stage under',lim,'ms:',sum(all(x<=lim for x in (10*b['emu']/b['ips'],10*b['gs']/b['ips'],b['h1'],b['h2'])) for b in G),'of',len(G))
import collections
print(collections.Counter(max((10*b['emu']/b['ips'],'emu'),(10*b['gs']/b['ips'],'gs'),(max(b['h1'],b['h2']),'geometry'))[1] for b in G))
