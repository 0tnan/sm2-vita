# state117.py <run> <sym> : for each thread, the part of the samples outside the program (in a call to the system: asleep, mostly), by caller
import sys,struct,bisect,collections,re
R,sym=sys.argv[1:3]; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]
b=open(R+'/profil.bin','rb').read(); n=struct.unpack_from('<5I',b); o=20
log=open(R+'/log.txt',errors='replace').read()
m=re.search(r'slide\D*([0-9A-Fa-f]{6,8})|text at ([0-9A-F]{8})',log); print('slide line:',m.group(0) if m else 'none')
for t,name in enumerate(('emu','vif1','gs','vif2','spu/iop')):
    c=collections.Counter()
    for i in range(n[t]):
        pc,lr=struct.unpack_from('<2I',b,o+8*i)
        if t==3 and pc>>28 in (0xA,0xB,0xC,0xD): pc^=0x40000000
        c[pc>>20]+=1
    o+=8*n[t]; print(name,n[t],[(hex(k),'%.1f %%'%(100*v/n[t])) for k,v in c.most_common(9)])
