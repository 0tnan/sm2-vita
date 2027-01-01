# parole.py <state.zip>... : every character that has a speech component and is speaking (the hero is only one of them)
import struct, subprocess, sys, zipfile
def ram(p):
    z=zipfile.ZipFile(p); raw=open(p,'rb').read(); i=z.getinfo('ram'); o=i.header_offset; nl,el=struct.unpack_from('<HH',raw,o+26)
    return subprocess.run(['zstd','-d','-c'],input=raw[o+30+nl+el:][:i.compress_size],capture_output=True).stdout
for p in sys.argv[1:]:
    r=ram(p); W=struct.unpack('<%dI'%(0x2000000//4),r[:0x2000000]); u=lambda a: W[(a&0x1FFFFFF)>>2]; f=lambda a: struct.unpack_from('<f',r,a&0x1FFFFFF)[0]
    hero=u(u(u(0x5E2A90)+456)+0) if 0 else u(u(0x5E2A90)+456)
    hc=u(u(hero+144)+56); key=u(hc)
    seen=set()
    for i in range(0x800000//4,0x1F00000//4):
        t=W[i]            # an entity's +144
        if 0x800000<t<0x1F00000 and not t&3:
            c=W[(t+56)>>2]
            if 0x800000<c<0x1F00000 and not c&3 and c not in seen and r[c+60]==1 and r[c+61]<2 and r[c+62]<2 and r[c+63]<2:
                h=u(c+44); k=h&0xffff
                if not h or k>400: continue
                q=u(0x5E3C70)+80*k
                if u(q+76)!=h>>16: continue
                seen.add(c); print('%-28s entity %07X %s comp %X req %X cur %X t %.2f handle %X sound %X state %d'%(p[-28:],4*i-144,'HERO' if c==hc else '',c,u(c+32),u(c+36),f(c+52),h,u(q+4),u(q+16)))
    if not seen: print('%-28s nobody'%p[-28:])
