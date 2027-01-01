import sys,zlib,struct
W,H=960,544
a,b=(open(x,'rb').read() for x in sys.argv[1:3]); D=bytearray(W*H); n=big=0; m=0
for i in range(W*H):
    if a[i*4:i*4+3]!=b[i*4:i*4+3]:
        d=max(abs(a[i*4+k]-b[i*4+k]) for k in range(3)); n+=1; big+=d>8; m=max(m,d); D[i]=min(255,60+d*4)
print('%s: %d pixels differ (%.3f %%), %d by more than 8, most %d'%(sys.argv[1].split('/')[-1],n,100*n/(W*H),big,m))
def ch(t,d): c=t+d; return struct.pack('>I',len(d))+c+struct.pack('>I',zlib.crc32(c))
rows=b''.join(b'\0'+bytes(D[y*W:(y+1)*W]) for y in range(H))
open(sys.argv[3],'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',W,H,8,0,0,0,0))+ch(b'IDAT',zlib.compress(rows,6))+ch(b'IEND',b''))
