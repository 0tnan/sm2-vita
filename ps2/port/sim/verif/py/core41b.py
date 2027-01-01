import sys,struct
N=eval(open(sys.argv[1]+'.notes.py').read())
u=lambda b,o:struct.unpack_from('<I',b,o)[0]
s=lambda b,o,n:b[o:o+n].split(b'\0')[0].decode('latin1')
# modules (vita-parse-core layout)
b=N['MODULE_INFO']; num=u(b,4); o=8; mods=[]
for i in range(num):
    o+=4; uid=u(b,o); nseg=u(b,o+0x48); name=s(b,o+0x20,0x20); o+=0x4c
    segs=[]
    for k in range(nseg):
        o+=4; segs.append((u(b,o+4+0) if 0 else u(b,o),u(b,o+4),u(b,o+8),u(b,o+12))); o+=0x10
    o+=0x10; mods.append((name,segs))
for m in mods: print(m[0],[tuple(hex(x) for x in q) for q in m[1]])
b=N['THREAD_REG_INFO']; num=u(b,4); o=8; regs={}
for i in range(num):
    sz=u(b,o); regs[u(b,o+4)]=(sz,[u(b,o+8+4*k) for k in range(32)]); o+=sz
def where(a):
    for n,sg in mods:
        for k,q in enumerate(sg):
            for base,size in ((q[1],q[2]),(q[2],q[3]),(q[0],q[1])):
                if size<0x8000000 and base>=0x80000000 and base<=a<base+size: return '%s@%d+%x'%(n,k+1,a-base)
    return '%08x'%a
b=N['THREAD_INFO']; num=u(b,4); o=8
for i in range(num):
    sz=u(b,o); uid=u(b,o+4); print('--',hex(uid),s(b,o+8,32),'size',sz,'status',hex(u(b,o+0x30)),'stop',hex(u(b,o+0x74)),'pc',hex(u(b,o+0x9c) if sz>=0xa0 else 0))
    if uid in regs:
        r=regs[uid][1]; print('   ',' '.join('%08x'%x for x in r[:16]),'| pc',where(r[15]),'lr',where(r[14]))
    o+=sz
print(N['SUMMARY_INFO'].replace(b'\0',b' ')[:200]); print(N['COREFILE_INFO'].hex())
