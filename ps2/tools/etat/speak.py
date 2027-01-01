# speak.py <state.zip>... : is the hero speaking, for the game?
import zipfile,struct,sys
for p in sys.argv[1:]:
    try: r=zipfile.ZipFile(p).read('ram')
    except Exception as e: print(p,'?',e); continue
    u=lambda a: struct.unpack_from('<I',r,a&0x1FFFFFF)[0]
    f=lambda a: struct.unpack_from('<f',r,a&0x1FFFFFF)[0]
    try:
        h=u(u(0x5E2A90)+456)
        if not h: print(p,'no hero'); continue
        k=u(h+144); s=u(k+56)
        hd=u(s+44); i=u(0x5E3C70)+80*(hd&0xffff)
        ok= hd and u(i+76)==hd>>16
        free=sum(1 for v in range(48) if r[0x61B588+168*v+132]==0)
        print('%-22s comp %X busy %d started %d req %d cur %d t %.2f handle %X -> %s | voices free %d'%(p,s,r[(s&0x1ffffff)+60],r[(s&0x1ffffff)+63],u(s+32),u(s+36),f(s+52),hd,('nsl %X state %d'%(u(i+4),u(i+16))) if ok else 'no instance',free))
    except Exception as e: print(p,'?',e)
