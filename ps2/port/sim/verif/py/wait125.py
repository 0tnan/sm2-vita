# wait125.py <run> <sym> <elf> [n] : the single instructions where the game's thread waits most, in the translated code (needs FIXED and PROFILE)
import sys,struct,re,bisect,collections,subprocess
d,sym,elf=sys.argv[1:4]; N=int(sys.argv[4]) if len(sys.argv)>4 else 40; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; log=open(d+'/log.txt',errors='replace').read()
slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo; ms=float(re.search(r'\[FIXED\].*? s: ([\d.]+) ms',log)[1])
b=open(d+'/profil.bin','rb').read(); n=struct.unpack('<5I',b[:20])[0]; c=collections.Counter()
for i in range(n): c[(struct.unpack_from('<I',b,20+8*i)[0]&~1)-slide]+=1
g=collections.Counter()
for a,v in c.items():
    k=bisect.bisect_right(A,a)-1
    if k>=0 and re.match(r'f_[0-9A-F]{8}',S[k][1]): g[a]=v
tot=sum(g.values()); one=sum(v for v in g.values() if v>=8)
print('game code %.1f ms; in instructions seen 8 times or more: %.1f ms'%(ms*tot/n,ms*one/n))
for a,v in g.most_common(N):
    k=bisect.bisect_right(A,a)-1; D=subprocess.run(['../../tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn','--start-address=0x%x'%(a-14),'--stop-address=0x%x'%(a+4),elf],capture_output=True,text=True).stdout.split('\n')
    I=[re.sub(r'\s+',' ',l.split('\t',1)[1])[:34] for l in D if re.match(r'\s*[0-9a-f]+:\t',l) and int(l.split(':')[0],16)<=a]
    print('%.2f ms %s+%x | %s'%(ms*v/n,S[k][1],a-S[k][0],' ; '.join(I[-4:])))
