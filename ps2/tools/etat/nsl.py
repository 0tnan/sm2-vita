# nsl.py <state.zip>... : the game's voices for streams (EE), and the sound module's streams (IOP)
import sys,struct,zipfile
for p in sys.argv[1:]:
    try: z=zipfile.ZipFile(p)
    except Exception as e: print(p,e); continue
    n=z.namelist(); r=z.read([x for x in n if x.endswith('ram') and 'iop' not in x.lower() and 'spu' not in x.lower()][0]) if 'ram' not in n else z.read('ram')
    io=[x for x in n if 'iop' in x.lower() and 'ram' in x.lower()]
    i=z.read(io[0])
    u=lambda a: struct.unpack_from('<I',r,a)[0]
    k=i.find(b'Queue (count %d/%d)')
    B=k-0x4ad0
    w=lambda a: struct.unpack_from('<I',i,B+a)[0]; h=lambda a: struct.unpack_from('<h',i,B+a)[0]
    print('##',p,'module at %X'%B)
    for v in range(0,8):
        e=0x61B588+168*v
        if r[e+132]: print('  voice',v,'state %d fl %02X kind %02X type %d sound %X inst %X mask %X'%(r[e+132],r[e+133],r[e+135],r[e+134],u(e+140),u(e+144),r[e+136]),'t1.stream',u(0x620000-9448+20*v))
    print('  disc reading %d dma %d | EE status'%(struct.unpack('<i',struct.pack('<I',w(0x5f00+0x3120)))[0],struct.unpack('<i',struct.pack('<I',w(0x5f00+0x30ec)))[0]),[r[0x61E4A0-0x0+0x550+j] for j in range(0)],[r[0x620000-7008+1360+j] for j in range(16)])
    for s in range(16):
        e=0x5f00+s*0xec; t=0x12B200+s*0x34
        q=struct.unpack_from('<4h',i,B+e+0xa4); fr=struct.unpack_from('<4h',i,B+e+0xb8)
        if w(e+0xd0)==1 and w(t+0x18)==0: continue
        print('  part',s,'st %d cur %d bufs %d %d queue n=%d free n=%d size %X'%(w(e+0xd0),h(e+0xc8),w(e+0xdc),w(e+0xe0),q[3],fr[3],w(e+0xe4)),'| stream state %d total %X pos %X nax %X id %X f30..33 %s'%(w(t+0x18),w(t),w(t+0x20),w(t+0x10),w(t+0x14),i[B+t+0x30:B+t+0x34].hex()))
        for j in range(4):
            a=0x5f00+0xed0+s*0x110+j*0x40
            if i[B+a+0x34] or i[B+a+0x35] or i[B+a+0x37]: print('     req',j,'id %X size %X got %X sent %X flags34.. %s'%(w(a),w(a+0x14),w(a+0x18),w(a+0x1c),i[B+a+0x34:B+a+0x3b].hex()))
