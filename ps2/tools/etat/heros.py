# heros.py <etats.zip...> : position et orientation du personnage principal dans chaque etat
import struct,subprocess,sys,zipfile,math
def ram(p):
    z=zipfile.ZipFile(p); raw=open(p,'rb').read(); i=z.getinfo('ram'); o=i.header_offset; nl,el=struct.unpack_from('<HH',raw,o+26)
    return subprocess.run(['zstd','-d','-c'],input=raw[o+30+nl+el:][:i.compress_size],capture_output=True).stdout
for p in sys.argv[1:]:
    r=ram(p); u=lambda a: struct.unpack_from('<I',r,a&0x1FFFFFF)[0]; f=lambda a,n: struct.unpack_from('<%df'%n,r,a&0x1FFFFFF)
    m=u(u(u(0x5E2A90)+456)+48); M=f(m,16)
    print('%-20s hero %8.3f %6.3f %8.3f  facing %5.2f %5.2f'%(p[-20:],M[12],M[13],M[14],M[8],M[10]))
