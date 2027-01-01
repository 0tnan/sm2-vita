# walk.py <core.elf> <notes base of the code, hex> <sp> <bytes> <sym> : return addresses on a stack
import sys,struct,bisect
b=open(sys.argv[1],'rb').read(); base=int(sys.argv[2],16); sp=int(sys.argv[3],16); k=int(sys.argv[4],16)
S=[]
for l in open(sys.argv[5],errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]
n=struct.unpack_from('<H',b,44)[0]; po=struct.unpack_from('<I',b,28)[0]
seg=[struct.unpack_from('<8I',b,po+32*i) for i in range(n)]
def rd(a,k):
    for s in seg:
        if s[0]==1 and s[2]<=a and a+k<=s[2]+s[4]: return b[s[1]+a-s[2]:s[1]+a-s[2]+k]
for o in range(0,k,4):
    d=rd(sp+o,4)
    if not d: continue
    v=struct.unpack('<I',d)[0]; t=''
    x=v-base+0x81000000
    if (v&1) and A[0]<=x<=A[-1]: i=bisect.bisect_right(A,x&~1)-1; t='<- %s +%x'%(S[i][1][:110],(x&~1)-A[i])
    print('%08x %04x: %08x %s'%(sp+o,o,v,t))
