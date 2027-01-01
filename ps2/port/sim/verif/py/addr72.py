# addr72.py <run> <elf> <sym> <thread> <function regex> [min samples] : annotated disassembly of one function with the samples on each instruction
import sys,struct,re,bisect,collections,subprocess
run,elf,sym,thread,rx=sys.argv[1:6]; MIN=int(sys.argv[6]) if len(sys.argv)>6 else 0
S=[]; lo=None
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
    if len(p)==3 and p[0] and p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]
log=open(run+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo
b=open(run+'/profil.bin','rb').read(); cnt=struct.unpack('<5I',b[:20]); o=20; T=thread.split('+'); c=collections.Counter(); tot=0
for t,n in enumerate(cnt):
    raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n]); o+=8*n
    if ('emu','vif1','gs','vif2','spu')[t] in T:
        tot+=n
        for i in range(n): c[(raw[2*i]&~1)-slide]+=1
V=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-'
for i,(a,n) in enumerate(S):
    if not re.search(rx,n): continue
    e=A[bisect.bisect_right(A,a)]; k=sum(v for x,v in c.items() if a<=x<e)
    if not k: continue
    print('== %s %d samples of %d'%(n[:120],k,tot))
    d=subprocess.run([V+'objdump','-d','-C','--no-show-raw-insn','--start-address=%d'%a,'--stop-address=%d'%e,elf],capture_output=True,text=True).stdout
    for l in d.split('\n'):
        m=re.match(r'\s*([0-9a-f]+):\s*(.*)',l)
        if m: x=int(m[1],16); print('%5s %s'%(c[x] or c[x+2] and '' or '',l[:150])) if MIN==0 or c[x]>=MIN else None
