import sys,struct
d=open(sys.argv[1],'rb').read()
phoff=struct.unpack_from('<I',d,28)[0]; n=struct.unpack_from('<H',d,44)[0]
segs=[struct.unpack_from('<8I',d,phoff+32*i) for i in range(n)]
def rd(a,k):
    for p in segs:
        if p[0]==1 and p[2]<=a and a+k<=p[2]+p[4]: return d[p[1]+a-p[2]:p[1]+a-p[2]+k]
a=int(sys.argv[2],16); k=int(sys.argv[3],16)
for o in range(0,k,32):
    b=rd(a+o,32)
    print('%08x'%(a+o), ' '.join('%08x'%x for x in struct.unpack('<8I',b)) if b else '?')
