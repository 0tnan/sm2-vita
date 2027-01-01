# sdis.py <ram> <code hex | function name> : the script's byte code
import struct
exec(open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'threads.py')).read().split("hits=[]")[0].replace("print(len(F)","(len(F)"))
import collections
h=lambda a: struct.unpack_from('<H',r,a)[0]; f=lambda x: struct.unpack('<f',struct.pack('<I',x))[0]
G={}
for t in (0x6075B8,0x6075BC):
    m=u(t); d=u(m+12)
    for i in range(u(m+16)):
        k=u(d+8*i); G[u(d+8*i+4)]=r[k:k+60].split(b'\0')[0].decode('latin1')
def text(p):
    s=r[p:p+50].split(b'\0')[0]
    return s.decode() if len(s)>2 and all(32<=c<127 for c in s) else None
N={1:4,2:4,3:4,4:4,5:2,6:2,7:2,8:4,9:4,10:4,11:2,12:2,0:0}
def dis(c,l):
    a=c; e=c+2*l; out=[]
    while a<e:
        w=h(a); at=(w>>4)&15; n=N.get(at,0); v=None
        if n==4: v=h(a+2)<<16|h(a+4)
        elif n==2: v=h(a+2); v-=(v&0x8000)*2
        t=''
        if at==5: t='-> +%X'%(a-c+2+n+v) 
        elif at==1: t='%g'%f(v) if w>>8 not in(0x3b,0x39) else '[%s]'%G.get(v,'%X'%v)
        elif at==9 : t=F.get(v,('%08X'%v,))[0]
        elif v is not None: t='%X'%(v&0xffffffff)+(' "%s"'%text(v) if n==4 and v<0x2000000 and text(v) else '')+(' [%s]'%G[v] if v in G else '')
        out.append((a-c,w,t)); a+=2+n
    return out
if __name__=='__main__':
    t=sys.argv[2]
    for b,(n,c,l) in sorted(F.items()):
        if n.startswith(t):
            print('== %s %X %X'%(n,c,l))
            for o,w,x in dis(c,l): print('%4X %04X %s'%(o,w,x))
