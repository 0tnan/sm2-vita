# stuck108.py <run folder> <sym> [least samples] : where a thread sleeps in the system for long: the return addresses on its stack (chaines.bin, PROFILE=1+thread)
import sys,struct,re,bisect,collections
d,sym=sys.argv[1:3]; least=int(sys.argv[3]) if len(sys.argv)>3 else 10; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW':
        S.append((int(p[0],16)&~1,p[2]))
        if p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; log=open(d+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo
def name(a):
    a=(a&~1)-slide
    if not A[0]<=a<=A[-1]+0x4000: return None
    i=bisect.bisect_right(A,a)-1; return '%s+%x'%(S[i][1].split('(')[0],a-A[i])
w=struct.unpack('<%dI'%(len(open(d+'/chaines.bin','rb').read())//4),open(d+'/chaines.bin','rb').read()); i=0; C=[]
while i+5<=len(w):
    assert w[i]==0xFFFFFFFF; n=w[i+4]; C.append((w[i+1],w[i+2],w[i+3],[(w[i+5+2*k],w[i+6+2*k]) for k in range(n)])); i+=5+2*n
i=0
while i<len(C):
    j=i
    while j<len(C) and C[j][:3]==C[i][:3]: j+=1
    if j-i>=least:
        print('%d samples from %d, pc %x lr %x'%((j-i)*2,i*2,C[i][0],C[i][1]))
        for o,v in C[i][3][:14]: print('     +%-5d %x %s'%(o,v,name(v)))
    i=max(j,i+1)
