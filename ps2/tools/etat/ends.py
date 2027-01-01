import zipfile,struct,sys
B=0x620000-7008
for p in sys.argv[1:]:
    z=zipfile.ZipFile(p); r=z.read('ram')
    m=[struct.unpack_from('<I',r,B+8+4*c)[0] for c in (0,1)]
    print('##',p,'endx %06X %06X'%tuple(m))
    for v in range(48):
        e=0x61B588+168*v
        if not r[e+132]: continue
        c=v//24; b=v%24
        a=B+28+28*b+672*c
        print('  v%d st %d kind %02X type %d stream-status %d endx %d rec %s'%(v,r[e+132],r[e+135],r[e+134],r[B+1360+struct.unpack_from('<I',r,0x620000-9448+20*v)[0]] if r[e+135]&2 else -1,(m[c]>>b)&1,r[a:a+28].hex(' ',4)))
