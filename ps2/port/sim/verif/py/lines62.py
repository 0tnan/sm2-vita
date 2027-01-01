# lines62.py <sim run> <sym> <elf> <function> [n] : instructions per vblank by source line, in the simulator
import sys,struct,bisect,collections,subprocess,re
R,sym,elf,want=sys.argv[1:5]; N=int(sys.argv[5]) if len(sys.argv)>5 else 30
S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]; nm=lambda a:S[bisect.bisect_right(A,a)-1][1]
f=open(R+'/prof1.bin','rb').read(); vb,nt=struct.unpack_from('<2I',f); o=8; C=collections.Counter(); calls=0
for _ in range(nt):
    tid,nb=struct.unpack_from('<2I',f,o); o+=8
    for _ in range(nb):
        a,sz,c=struct.unpack_from('<3I',f,o); o+=12; code=f[o:o+(sz&~1)]; o+=sz&~1
        if a>=0xA0000000 or a<A[0] or want not in nm(a): continue
        if a==A[bisect.bisect_right(A,a)-1]: calls+=c
        i=0
        while i<len(code):
            h=code[i]|code[i+1]<<8; C[a+i]+=c; i+=4 if h>>11 in(29,30,31) else 2
ad=sorted(C); out=subprocess.run([__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-addr2line','-e',elf]+['%x'%a for a in ad],capture_output=True,text=True).stdout.split('\n')
L=collections.Counter()
for a,l in zip(ad,out): L[re.sub(r'.*/','',l).split(' ')[0]]+=C[a]
print('%.0f instructions, %.0f calls per vblank'%(sum(C.values())/vb,calls/vb))
for l,k in L.most_common(N): print('  %8.0f  %s'%(k/vb,l))
