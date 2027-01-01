# hot125.py <run> <sym> <elf> <thread> <function> [n] : the hottest instructions of a function, with what is around them
import sys,struct,re,collections,subprocess
d,sym,elf,th,fn=sys.argv[1:6]; N=int(sys.argv[6]) if len(sys.argv)>6 else 14; t=('emu','vif1','gs','vif2','iop').index(th); S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); i=[k for k,(a,s) in enumerate(S) if s.startswith(fn)][0]; a0,a1=S[i][0],S[i+1][0]
log=open(d+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo; ms=float(re.search(r'\[FIXED\].*? s: ([\d.]+) ms',log)[1])
b=open(d+'/profil.bin','rb').read(); n=struct.unpack('<5I',b[:20]); o=20+8*sum(n[:t]); c=collections.Counter()
for k in range(n[t]):
    pc=struct.unpack_from('<I',b,o+8*k)[0]
    if t==3 and pc>>28 in (0xC,0xD,0xA,0xB): pc^=0x40000000
    pc=(pc&~1)-slide
    if a0<=pc<a1: c[pc]+=1
D=subprocess.run(['../../tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn','--start-address=0x%x'%a0,'--stop-address=0x%x'%a1,elf],capture_output=True,text=True).stdout.split('\n')
I=[(int(m[1],16),l) for l in D if (m:=re.match(r'\s*([0-9a-f]+):\t',l))]; at={a:k for k,(a,_) in enumerate(I)}
print(S[i][1][:80],'%.2f ms, %d instructions'%(ms*sum(c.values())/n[t],len(I)))
for pc,v in c.most_common(N):
    print('--- %.2f ms at %x'%(ms*v/n[t],pc)); k=at.get(pc,0)
    for q in range(max(0,k-3),min(len(I),k+2)): print('   %s%s'%('>' if q==k else ' ',I[q][1].replace('\t',' ')[:110]))
