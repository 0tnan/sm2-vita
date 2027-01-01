# calls125.py <run> <sym> <elf> [n] : for the thread whose stack is kept (PROFILE), the time outside the program, by the function of the system that it called (needs FIXED)
import sys,struct,re,bisect,collections,subprocess
d,sym,elf=sys.argv[1:4]; N=int(sys.argv[4]) if len(sys.argv)>4 else 30; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; end=A[-1]+0x4000; log=open(d+'/log.txt',errors='replace').read()
slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo; ms=float(re.search(r'\[FIXED\].*? s: ([\d.]+) ms',log)[1])
w=struct.unpack('<%dI'%(len(open(d+'/chaines.bin','rb').read())//4),open(d+'/chaines.bin','rb').read()); nm=lambda a: S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<=end else None
i=0; R=[]; tot=0
while i+5<=len(w):
    if w[i]!=0xFFFFFFFF: i+=1; continue
    pc,lr,sp,n=w[i+1:i+5]; ret=[w[i+6+2*k] for k in range(n)]; i+=5+2*n; tot+=1
    if nm((pc&~1)-slide): continue
    c=[(lr&~1)-slide] if nm((lr&~1)-slide) else []
    R.append(c+[(r&~1)-slide for r in ret])
# the instruction before a return address: bl/blx to what
need=sorted({a for r in R for a in r[:4]}); T={}
txt=subprocess.run(['../../tools/vitasdk/bin/arm-vita-eabi-objdump','-d','--no-show-raw-insn',elf],capture_output=True,text=True).stdout
prev=None; want=set(need)
for l in txt.split('\n'):
    m=re.match(r'\s*([0-9a-f]+):\t(\S+)\s*(.*)',l)
    if not m: continue
    a=int(m[1],16)
    if a in want and prev: T[a]=prev
    prev=(m[2],m[3])
c=collections.Counter(); W=collections.defaultdict(collections.Counter)
for r in R:
    for a in r[:4]:
        op=T.get(a)
        if op and op[0] in('bl','blx'):
            t=re.search(r'<([^>+]+)',op[1]); k=t[1] if t else 'by a pointer'
            c[k]+=1; W[k][nm(a)[:50]]+=1; break
    else: c['?']+=1
print('%d samples, outside %.2f ms of an image of %.1f'%(tot,ms*len(R)/tot,ms))
for k,v in c.most_common(N): print('  %5.2f ms  %-46s < %s'%(ms*v/tot,k[:46],', '.join('%s %d%%'%(a,100*b/v) for a,b in W[k].most_common(2))))
