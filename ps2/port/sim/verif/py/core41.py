# Reads a psp2core dump: threads, registers, module bases, stack.
import sys,struct
d=open(sys.argv[1],'rb').read()
phoff=struct.unpack_from('<I',d,28)[0]; n=struct.unpack_from('<H',d,44)[0]
segs=[struct.unpack_from('<8I',d,phoff+32*i) for i in range(n)]
notes={}
for p in segs:
    t,off,va,pa,fs,ms,fl,al=p
    if t==4:
        o=off
        while o<off+fs:
            ns,ds,ty=struct.unpack_from('<3I',d,o); o+=12
            nm=d[o:o+ns].rstrip(b'\0').decode('latin1'); o+=(ns+3)&~3
            notes[nm]=d[o:o+ds]; o+=(ds+3)&~3
print({k:len(v) for k,v in notes.items()})
print('segments:'); 
for p in segs:
    if p[0]==1: print('  va %08x size %x file %x fl %x'%(p[2],p[5],p[4],p[6]))
open(sys.argv[1]+'.notes.py','w').write(repr(notes))
