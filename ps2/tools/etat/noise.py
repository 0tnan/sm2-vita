# noise.py <dir>... : how noisy each picture is (corrupted textures: far above the others)
import sys,glob,struct
for d in sys.argv[1:]:
    out=[]
    for f in sorted(glob.glob(d+'/s??.bmp')):
        b=open(f,'rb').read(); o,=struct.unpack_from('<I',b,10); w,h=struct.unpack_from('<ii',b,18); bpp=struct.unpack_from('<H',b,28)[0]//8
        s=(w*bpp+3)&~3; n=t=0
        for y in range(20,abs(h)-20,7):
            r=b[o+y*s:o+y*s+w*bpp]
            for x in range(0,(w-2)*bpp,bpp*3): t+=abs(r[x]-r[x+bpp])+abs(r[x+1]-r[x+bpp+1]); n+=1
        out.append('%.0f'%(t/n))
    print(d,' '.join(out))
