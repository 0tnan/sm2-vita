# inst88.py <run folder> <elf> <sym> <thread> <function> [n] : the instructions of a function the samples fall on
import sys,struct,re,collections,subprocess
d,elf,sym,th,fn=sys.argv[1:6]; N=int(sys.argv[6]) if len(sys.argv)>6 else 25; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0]:
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); a=[x for x,k in S if fn in k][0]; e=min(x for x,_ in S if x>a)
slide=(int(re.search(r'main at 0x([0-9a-f]+)',open(d+'/log.txt',errors='replace').read())[1],16)&~1)-lo
b=open(d+'/profil.bin','rb').read(); n=struct.unpack('<5I',b[:20]); t=('emu','vif1','gs','vif2','spu').index(th); o=20+8*sum(n[:t])
c=collections.Counter((struct.unpack_from('<I',b,o+8*i)[0]&~1)-slide for i in range(n[t])); q={k:v for k,v in c.items() if a<=k<e}
dis=subprocess.run([__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-objdump','-d','-l','--start-address=%d'%a,'--stop-address=%d'%e,elf],capture_output=True,text=True).stdout.split('\n')
src='';L=[]
for l in dis:
    m=re.match(r'\s*([0-9a-f]+):\t[0-9a-f ]+\t(.*)',l)
    if m: L.append((int(m[1],16),m[2].replace('\t',' '),src))
    elif re.search(r':\d+',l): src=l.split('/')[-1]
tot=sum(q.values()); print(fn,tot,'samples of',n[t]); by=collections.Counter()
for x,i,s in L: by[s]+=q.get(x,0)
for s,v in by.most_common(14): print('  line %5d %s'%(v,s))
for x,i,s in sorted(L,key=lambda y:-q.get(y[0],0))[:N]: print('%5d %x %-46s %s'%(q.get(x,0),x,i[:46],s))
