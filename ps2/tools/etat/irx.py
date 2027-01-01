import struct,sys,capstone
d=open(sys.argv[1],'rb').read()
ph,=struct.unpack_from('<I',d,28); sh,=struct.unpack_from('<I',d,32); ns,=struct.unpack_from('<H',d,48); sx,=struct.unpack_from('<H',d,50)
img=bytearray(d[0xa0:0xa0+0x4d7c]) if len(sys.argv)<3 else None
secs=[struct.unpack_from('<10I',d,sh+40*i) for i in range(ns)]
names=secs[sx]; nm=lambda o:d[names[4]+o:d.index(b'\0',names[4]+o)].decode()
rel={}
for s in secs:
    if s[1]==9:
        his=[]
        for k in range(0,s[5],8):
            o,i=struct.unpack_from('<II',d,s[4]+k); rel[o]=i&0xff
print([(nm(s[0]),hex(s[3]),hex(s[4]),hex(s[5])) for s in secs],file=sys.stderr)
t=[s for s in secs if nm(s[0])=='.text'][0]
md=capstone.Cs(capstone.CS_ARCH_MIPS,capstone.CS_MODE_MIPS32|capstone.CS_MODE_LITTLE_ENDIAN); 
# import tables
base=t[4]-t[3]
imp={}
a=t[3]
while a<t[3]+t[5]-20:
    w,=struct.unpack_from('<I',d,base+a)
    if w==0x41e00000:
        lib=d[base+a+12:base+a+20].split(b'\0')[0].decode(); a+=20
        while struct.unpack_from('<I',d,base+a)[0]!=0:
            imp[a]=lib+'#%d'%(struct.unpack_from('<I',d,base+a+4)[0]&0xffff); a+=8
    a+=4
ro=[s for s in secs if nm(s[0])=='.rodata'][0]
hi={}
for a in range(t[3],t[3]+t[5],4):
    w,=struct.unpack_from('<I',d,base+a)
    x=list(md.disasm(struct.pack('<I',w),a)); s='%s %s'%(x[0].mnemonic,x[0].op_str) if x else '.word %08X'%w
    r=rel.get(a); c=''
    if r==4:
        tg=(w&0x3ffffff)<<2; s='jal %05X'%tg; c=imp.get(tg,'')
    elif r==5: hi[(w>>16)&31]=(w&0xffff)<<16
    elif r==6:
        b=(w>>21)&31; lo=w&0xffff; lo-=0x10000 if lo&0x8000 else 0
        ad=hi.get(b,0)+lo; c='[%05X]'%ad
        if ro[3]<=ad<ro[3]+ro[5]:
            o=ro[4]+ad-ro[3]; c+=' "'+d[o:d.index(b'\0',o)][:60].decode('latin1').replace('\n','\\n')+'"'
    if a in imp: s='== IMPORT '+imp[a]
    print('%05X  %-34s %s'%(a,s,c))
