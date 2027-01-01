# heapread.py <dump>... : which blocks of the game's heap a list reads (SM2_HAZARD_DUMP)
import sys,struct,collections,bisect
for f in sys.argv[1:]:
    b=open(f,'rb').read(); n=struct.unpack_from('<I',b)[0]; R=[struct.unpack_from('<II',b,4+8*i) for i in range(n)]; r=b[4+8*n:]
    # the heap: the longest walk of blocks that ends at the top of dlmalloc's state (first bin: top at av_+?)
    best=None
    for start in range(0x700000,0x1a00000,8):
        s=struct.unpack_from('<I',r,start+4)[0]
        if not(s&1) or (s&~3)<16 or (s&2): continue
        if best and start<best[1]: continue
        a=start; k=0
        while a<0x1fffff0:
            z=struct.unpack_from('<I',r,a+4)[0]&~3
            if z<16 or z&7 or a+z>0x2000000: break
            a+=z; k+=1
        if not best or k>best[2]: best=(start,a,k)
        if k>5000: break
    start,end,k=best; print(f.split('/')[-1],'heap %x..%x, %d blocks; list: %d ranges, %d KB'%(start,end,k,n,sum(s for _,s in R)//1024))
    H=[];a=start
    while a<end: H.append(a); a+=struct.unpack_from('<I',r,a+4)[0]&~3
    H.append(end); used=collections.defaultdict(int); out=collections.Counter()
    for at,size in R:
        if at<start or at>=end: out[at>>20]+=size; continue
        i=bisect.bisect_right(H,at)-1
        while i<len(H)-1 and H[i]<at+size: used[i]+=min(H[i+1],at+size)-max(H[i],at); i+=1
    print('  outside the heap: KB by MB',{hex(k<<20):v//1024 for k,v in out.items()})
    C=collections.defaultdict(list)
    for i,u in used.items():
        w=struct.unpack_from('<4I',r,H[i]+8); al=(H[i]+8)&15; w=struct.unpack_from('<4I',r,(H[i]+8+15)&~15); size=H[i+1]-H[i]
        C['%08x %08x align %d'%(w[0],w[1] if w[1]<16 else 0xffffffff,al)].append((H[i]+8,size,u))
    for k,v in sorted(C.items(),key=lambda x:-len(x[1]))[:25]: print('  ',k,len(v),'blocks',sum(s for _,s,_ in v)//1024,'KB, read',sum(u for *_,u in v)//1024,'KB',['%x+%x'%(a,s) for a,s,_ in v[:3]])
