# xref.py "<string>"... : code that builds the address of a string (or 0xADDR)
import struct, sys, re
r=open(__import__('os').environ['RAM'],'rb').read()
T0,T1=0x100000,0x5A1E50
w=struct.unpack_from('<%dI'%((T1-T0)//4),r,T0)
want={}
for a in sys.argv[1:]:
    if a.startswith('0x'): want[int(a,16)]=a; continue
    for m in re.finditer(re.escape(a.encode()),r[:0x2000000]):
        s=m.start()
        while s and r[s-1]>=32 and r[s-1]<127: s-=1
        want[s]=r[s:s+60].split(b'\0')[0].decode('latin1')
def start(i):
    while i and not (w[i]&0xFFFF8000==0x27BD8000): i-=1   # addiu sp,sp,-n
    return T0+4*i
hi={}
for i,x in enumerate(w):
    op=x>>26
    if op==15: hi[(x>>16)&31]=(i,(x&0xFFFF)<<16)
    elif op in (9,35,43,49,57,55,63,32,36,33,37,40,41):
        rs=(x>>21)&31
        if rs in hi and i-hi[rs][0]<40:
            im=x&0xFFFF; im-= (im&0x8000)*2; a=(hi[rs][1]+im)&0xFFFFFFFF
            if a in want: print('%08X in %08X op %2d -> %08X %s'%(T0+4*i,start(i),op,a,want[a]))
