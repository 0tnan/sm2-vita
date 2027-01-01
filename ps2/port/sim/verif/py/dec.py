import sys,struct
d=open(sys.argv[1],'rb').read(); a=int(sys.argv[2],16); e=int(sys.argv[3],16)
po=struct.unpack_from('<I',d,28)[0]; n=struct.unpack_from('<H',d,44)[0]
seg=[struct.unpack_from('<8I',d,po+32*i) for i in range(n)]
def rd(a,k):
    for p in seg:
        if p[0]==1 and p[2]<=a and a+k<=p[2]+p[4]: return d[p[1]+a-p[2]:p[1]+a-p[2]+k]
N={0:'PRIM',1:'RGBAQ',2:'ST',3:'UV',4:'XYZF2',5:'XYZ2',6:'TEX0_1',7:'TEX0_2',8:'CLAMP_1',0xc:'XYZF3',0xd:'XYZ3',0x14:'TEX1_1',0x18:'XYOFFSET',0x1a:'PRMODECONT',0x3f:'TEXFLUSH',0x40:'SCISSOR',0x42:'ALPHA_1',0x47:'TEST_1',0x4c:'FRAME_1',0x4e:'ZBUF_1',0x50:'BITBLTBUF',0x51:'TRXPOS',0x52:'TRXREG',0x53:'TRXDIR',0x78:'KNOWN_IMAGE',0x79:'MESH_CONST',0x7a:'GPU_MESH',0x7b:'AREA_END',0x7c:'GPU_STRIP',0x7d:'PACKED_V'}
while a<e:
    b=rd(a,16)
    if not b: a+=16; continue
    r=b[0]; v=struct.unpack('<Q',b[8:])[0]; pad=b[1:8].hex(); k=0
    if r in (0x78,0x79,0x7a,0x7c): k=v&0xffffffff
    if r==0x7d: k=(v&0xffffffff)*2
    print('%08x %02x %-11s %016x pad %s%s'%(a,r,N.get(r,'?'),v,pad,' skip %d'%k if k else ''))
    a+=16*(1+(k if k<0x1000 else 0))
