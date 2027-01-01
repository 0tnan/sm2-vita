# hotpc.py <sym> <thread> <n> <run>... : the instructions (PC) with the most samples, over all functions, and how concentrated the time is
import sys,struct,re,bisect,collections,os
sym,only,N=sys.argv[1],sys.argv[2],int(sys.argv[3]); runs=sys.argv[4:]
S=[];lo=None
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
    if len(p)==3 and p[0] and p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]; names=('emu','vif1','gs','vif2','spu')
C=collections.Counter(); tot=0
for d in runs:
    log=open(d+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo
    b=open(d+'/profil.bin','rb').read(); cnt=struct.unpack('<5I',b[:20]); o=20
    for t,n in enumerate(cnt):
        raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n]); o+=8*n
        if names[t]!=only: continue
        tot+=n
        for i in range(n):
            a=(raw[2*i]&~1)-slide
            if A[0]<=a<=A[-1]+0x4000: C[a]+=1
print(only,tot,'samples, in the program',sum(C.values()))
s=sorted(C.values(),reverse=True); 
for k in (50,200,1000,5000): print('the %d hottest instructions: %.1f %% of the thread'%(k,100*sum(s[:k])/tot))
for a,c in C.most_common(N):
    i=bisect.bisect_right(A,a)-1; print('%5.2f %%  %08x  %s+%x'%(100*c/tot,a,S[i][1][:80],a-S[i][0]))
