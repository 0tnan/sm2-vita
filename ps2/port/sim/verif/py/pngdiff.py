# pngdiff.py <a.png> <b.png> [out.png] : how far apart two photos of the console are (banc.sh, IMAGES=); out: where, ten times stronger
import sys,zlib,struct
def rd(p):
    b=open(p,'rb').read(); o=8; d=b''
    while o<len(b):
        n=struct.unpack('>I',b[o:o+4])[0]; t=b[o+4:o+8]
        if t==b'IHDR': w,h,_,ct=struct.unpack('>IIBB',b[o+8:o+18]); assert ct==2
        if t==b'IDAT': d+=b[o+8:o+8+n]
        o+=12+n
    r=zlib.decompress(d); s=w*3+1; assert all(r[y*s]==0 for y in range(h))
    return w,h,b''.join(r[y*s+1:y*s+s] for y in range(h))
w,h,a=rd(sys.argv[1]); _,_,b=rd(sys.argv[2])
D=bytes(abs(x-y) for x,y in zip(a,b)); H=[0]*256
for p in range(0,len(D),3): H[max(D[p:p+3])]+=1
n=w*h; c=lambda k:100*sum(H[k:])/n
print('%s: different %.2f %%, by 3 or more %.2f %%, 9 or more %.2f %%, 33 or more %.3f %%, mean %.3f'%(sys.argv[2].split('/')[-1],c(1),c(3),c(9),c(33),sum(D)/len(D)))
if len(sys.argv)>3:
    rows=b''.join(b'\0'+bytes(min(255,x*10) for x in D[y*w*3:y*w*3+w*3]) for y in range(h))
    k=lambda t,x: struct.pack('>I',len(x))+t+x+struct.pack('>I',zlib.crc32(t+x))
    open(sys.argv[3],'wb').write(b'\x89PNG\r\n\x1a\n'+k(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+k(b'IDAT',zlib.compress(rows,1))+k(b'IEND',b''))
