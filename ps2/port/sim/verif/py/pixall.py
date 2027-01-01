"""pixall.py a b : every picture of two runs (SM2_PICTURE=all): pixels that differ, and by more than 24, then the worst one as PNG (a over b)"""
import sys,glob,re,zlib,struct,os
A,B,out=sys.argv[1:4]; W,H=960,544
def idx(p): return {int(re.search(r'\.(\d+)\.raw$',f).group(1)):f for f in glob.glob(p+'.*.raw')}
a,b=idx(A),idx(B); worst=(-1,None); L=[]
for n in sorted(set(a)&set(b)):
    x,y=open(a[n],'rb').read(),open(b[n],'rb').read()
    if len(x)!=len(y) or x==y: L.append((n,0,0)); continue
    d=big=0
    for r in range(H):
        p,q=x[r*W*4:(r+1)*W*4],y[r*W*4:(r+1)*W*4]
        if p==q: continue
        for i in range(0,W*4,4):
            if p[i:i+3]!=q[i:i+3]:
                d+=1; big+=max(abs(p[i]-q[i]),abs(p[i+1]-q[i+1]),abs(p[i+2]-q[i+2]))>24
    L.append((n,d,big))
    if big>worst[0]: worst=(big,n)
print(os.path.basename(A),os.path.basename(B),len(L),'pictures,',sum(1 for l in L if l[1]),'differ; pixels over 24: most',max([l[2] for l in L] or [0]),'|',' '.join('%d:%d/%d'%l for l in L if l[1])[:230])
if worst[1] is not None and worst[0]>300:
    def ch(t,d): c=t+d; return struct.pack('>I',len(d))+c+struct.pack('>I',zlib.crc32(c))
    R=b''
    for f in (a[worst[1]],b[worst[1]]):
        d=open(f,'rb').read(); m=bytearray(W*H*3); m[0::3]=d[0::4]; m[1::3]=d[1::4]; m[2::3]=d[2::4]
        for r in range(H): R+=b'\0'+bytes(m[r*W*3:(r+1)*W*3])
    open(out,'wb').write(b'\x89PNG\r\n\x1a\n'+ch(b'IHDR',struct.pack('>IIBBBBB',W,2*H,8,2,0,0,0))+ch(b'IDAT',zlib.compress(R,6))+ch(b'IEND',b'')); print('   worst: picture',worst[1],'in',out)
