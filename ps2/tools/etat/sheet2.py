import sys,struct
# sheet2.py <out.bmp> <cols> <bmp>... : BMPs of any size (24/32 bits), halved
def load(p):
    b=open(p,'rb').read(); off=struct.unpack('<I',b[10:14])[0]; w,h=struct.unpack('<ii',b[18:26]); bpp=struct.unpack('<H',b[28:30])[0]//8
    st=(w*bpp+3)&~3; rows=[b[off+y*st:off+y*st+w*bpp] for y in range(abs(h))]
    if h>0: rows.reverse()
    return w,abs(h),[b''.join(r[x*bpp:x*bpp+3]+b'\0' for x in range(0,w-1,2)) for r in rows[::2]]
out,cols=sys.argv[1],int(sys.argv[2]); im=[load(p) for p in sys.argv[3:]]
W=max(i[0]//2 for i in im); H=max(len(i[2]) for i in im); rows=[]
while len(im)%cols: im.append((0,0,[]))
for k in range(0,len(im),cols):
    for y in range(H): rows.append(b''.join((i[2][y] if y<len(i[2]) else b'').ljust(W*4,b'\0') for i in im[k:k+cols]))
b=b''.join(rows); open(out,'wb').write(b'BM'+struct.pack('<IIIIiiHHIIIIII',54+len(b),0,54,40,W*cols,-len(rows),1,32,0,len(b),0,0,0,0)+b)
