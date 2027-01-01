import struct,sys
r=open(sys.argv[1],'rb').read()
u=lambda a: struct.unpack_from('<I',r,a&0x1FFFFFF)[0]; f=lambda a: struct.unpack_from('<f',r,a&0x1FFFFFF)[0]
s=lambda a: r[a&0x1FFFFFF:(a&0x1FFFFFF)+60].split(b'\0')[0].decode('latin1')
print('status', end=' ')
for t in (0x6075B8,0x6075BC):
    m=u(t); d=u(m+12); n=u(m+16); print('table %08X n %d'%(m,n))
    for i in range(n):
        k,v=u(d+8*i),u(d+8*i+4); nm=s(k)
        if len(sys.argv)>2 and not any(x in nm for x in sys.argv[2:]): continue
        print('  %-44s %08X = %08X %g'%(nm,v,u(v),f(v)))
p=u(u(0x5E3B70)); e=u(u(0x5E3B70)+4)
for i in range((e-p)//4):
    q=u(p+4*i)+24
    print('partition %d %08X: busy %d, list A %s, list B %s'%(i,q,u(q+4),'empty' if u(u(q+68))==u(q+68) else 'NOT EMPTY','empty' if u(u(q+76))==u(q+76) else 'NOT EMPTY'))
