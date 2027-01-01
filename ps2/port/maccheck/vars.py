# vars.py <state.zip> [word] : the variables of the game's scripts, name and value (tables at 6075B8 and 6075BC)
import sys,struct,zipfile,zlib
import subprocess
i=zipfile.ZipFile(sys.argv[1]).getinfo('ram'); f=open(sys.argv[1],'rb'); f.seek(i.header_offset); h=f.read(30)
a,b=struct.unpack_from('<2H',h,26); f.seek(a+b,1)
best=subprocess.run(['zstd','-dqc'],input=f.read(i.compress_size),stdout=subprocess.PIPE).stdout[:32<<20]
u=lambda a: struct.unpack_from('<I',best,a&0x1FFFFFC)[0]
s=lambda a: best[a&0x1FFFFFF:best.index(b'\0',a&0x1FFFFFF)].decode('latin1')
for t in(0x6075B8,0x6075BC):
    t=u(t); d,c=u(t+12),u(t+16); print('table %X: %d'%(t,c))
    for i in range(c):
        name=s(u(d+8*i)); p=u(d+8*i+4)
        if len(sys.argv)<3 or any(w in name.lower() for w in sys.argv[2:]): print('  ',name,round(struct.unpack_from('<f',best,p&0x1FFFFFC)[0],3))
