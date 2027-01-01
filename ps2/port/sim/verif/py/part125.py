# part125.py <run> <sym> <elf> <thread> <function> [step] : a function's time by stretches of code, with the source lines (needs FIXED)
import sys,struct,re,collections,subprocess
d,sym,elf,th,fn=sys.argv[1:6]; step=int(sys.argv[6]) if len(sys.argv)>6 else 96; t=('emu','vif1','gs','vif2','iop').index(th); S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); i=[k for k,(a,s) in enumerate(S) if s.startswith(fn)][0]; a0,a1=S[i][0],S[i+1][0]
log=open(d+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo; ms=float(re.search(r'\[FIXED\].*? s: ([\d.]+) ms',log)[1])
b=open(d+'/profil.bin','rb').read(); n=struct.unpack('<5I',b[:20]); o=20+8*sum(n[:t]); c=collections.Counter()
for k in range(n[t]):
    pc=(struct.unpack_from('<I',b,o+8*k)[0]&~1)-slide
    if a0<=pc<a1: c[(pc-a0)//step]+=1
for q in sorted(c):
    v=ms*c[q]/n[t]
    if v<0.04: continue
    a=a0+q*step; D=subprocess.run(['../../tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn','--start-address=0x%x'%a,'--stop-address=0x%x'%(a+step),elf],capture_output=True,text=True).stdout.split('\n')
    I=[re.sub(r'\s+',' ',l.split('\t',1)[1])[:44] for l in D if re.match(r'\s*[0-9a-f]+:\t',l)]
    print('%x %.2f ms | %s'%(a,v,' ; '.join(I[:7])))
