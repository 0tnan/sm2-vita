# texblocks.py <state.zip>... : the blocks of the game's heap that begin with a chain to send a texture (CNT 5, GIF tag of 3 A+D, TRXREG...)
import sys,zipfile,struct
prev=None
for f in sys.argv[1:]:
    z=zipfile.ZipFile(f); n=[i for i in z.namelist() if i=='ram']
    if not n: print(f,[ (i.filename,i.file_size) for i in z.infolist() if i.file_size>1000000]); continue
    r=z.read(n[0]); B={}; i=-1
    pat=struct.pack('<Q',0x10000005)[:4]
    while 1:
        i=r.find(pat,i+1)
        if i<0: break
        if i&15: continue
        t=struct.unpack_from('<4I',r,i+16); x=struct.unpack_from('<4I',r,i+32)
        if (t[0]&0x7fff)!=3 or x[2]!=0x52: continue
        size=struct.unpack_from('<I',r,i-4)[0]
        B[i]=(size,x[0],x[1])
    heads={a:s for a,(s,_,_) in B.items() if (s&~3)>=0x80 and (s&~3)<0x10000 and (s&~3)%8==0}
    print(f.split('/')[-2:],len(B),'chains,',len(heads),'at the head of a block; sizes', sorted({hex(s) for s in heads.values()})[:12])
    print('   0x361:',[hex(a) for a,s in heads.items() if s==0x361][:10], 'with 16x2 first:',[hex(a) for a,(s,w,h) in B.items() if (w,h)==(16,2) and a in heads][:8])
    if prev is not None:
        gone=[a for a in prev if a not in heads]; new=[a for a in heads if a not in prev]
        print('   gone',len(gone),[ (hex(a),hex(prev[a])) for a in gone][:10],'new',len(new))
    prev=heads
