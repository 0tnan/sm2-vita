import sys,struct,mmap,collections
for f in sys.argv[1:]:
    F=open(f,'rb'); d=mmap.mmap(F.fileno(),0,access=mmap.ACCESS_READ); n=len(d)//4; o=0; P=collections.OrderedDict(); order=[]
    while o+17*4<len(d):
        magic,=struct.unpack_from('<I',d,o); h=struct.unpack_from('<16I',d,o+4); o+=68
        if magic==0x54524F48: continue
        data=d[o:o+h[1]*16]; o+=h[1]*16
        while o+16<len(d):
            k,=struct.unpack_from('<I',d,o); o+=4
            if k==0x4B43494B: o+=4+16384; continue
            if k==0x52415453: o+=4*17
            w,=struct.unpack_from('<I',d,o); o+=4+w*4+16384
            if k!=0x52415453: break
        if h[2]!=0x18: continue
        order.append((h[0]&0x1FFFFFF,h[1],data))
    by=collections.defaultdict(list)
    for a,q,x in order: by[a].append((q,x))
    same=ch=0; ex=[]
    for a,v in by.items():
        for i in range(1,len(v)):
            if v[i]==v[i-1]: same+=1
            else:
                ch+=1
                if v[i][0]==v[i-1][0]:
                    p,q=v[i-1][1],v[i][1]; D=[k for k in range(0,len(p),4) if p[k:k+4]!=q[k:k+4]]; ex.append((hex(a),v[i][0],len(D),D[:6]))
                else: ex.append((hex(a),v[i-1][0],v[i][0]))
    print(f.split('/')[-1],len(order),'pieces',len(by),'places; seen again the same',same,'changed',ch,ex[:12])
