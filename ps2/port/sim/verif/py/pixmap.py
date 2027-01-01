"""pixmap.py a.raw b.raw out.png : the second picture above where they differ (white: by more than 24, colours: x8), and how much by level"""
import sys,zlib,struct
W,H=960,544
x,y=open(sys.argv[1],'rb').read(),open(sys.argv[2],'rb').read(); hist={}
m=bytearray(W*H*3)
for i in range(W*H):
    p=x[i*4:i*4+3]; q=y[i*4:i*4+3]
    if p!=q:
        d=max(abs(p[k]-q[k]) for k in range(3)); hist[min(d,40)]=hist.get(min(d,40),0)+1
        if d>24: m[i*3:i*3+3]=b'\xff\xff\xff'
        else: m[i*3:i*3+3]=bytes(min(255,40+abs(p[k]-q[k])*8) for k in range(3))
n=bytearray(W*H*3); n[0::3]=y[0::4]; n[1::3]=y[1::4]; n[2::3]=y[2::4]
R=b''.join(b'\0'+bytes(n[r*W*3:(r+1)*W*3]) for r in range(H))+b''.join(b'\0'+bytes(m[r*W*3:(r+1)*W*3]) for r in range(H))
def ch(t,d): c=t+d; return struct.pack('>I',len(d))+c+struct.pack('>I',zlib.crc32(c))
open(sys.argv[3],'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',W,2*H,8,2,0,0,0))+ch(b'IDAT',zlib.compress(R,6))+ch(b'IEND',b''))
print(sorted(hist.items()))
