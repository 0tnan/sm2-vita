# calls.py 0xF... : who calls these functions (jal) or holds their address in data
import struct, sys
r=open(__import__('os').environ['RAM'],'rb').read()
T0,T1=0x100000,0x5A1E50
w=struct.unpack_from('<%dI'%((T1-T0)//4),r,T0); d=struct.unpack_from('<%dI'%((0x2000000)//4),r,0)
def start(i):
    while i and not (w[i]&0xFFFF8000==0x27BD8000): i-=1
    return T0+4*i
for a in sys.argv[1:]:
    a=int(a,16); j=0x0C000000|(a>>2); jj=0x08000000|(a>>2)
    print('%08X:'%a,' '.join('%08X(%08X)'%(T0+4*i,start(i)) for i,x in enumerate(w) if x in(j,jj)),'| data',' '.join('%08X'%(4*i) for i,x in enumerate(d) if x==a and not T0<=4*i<T1)[:200])
