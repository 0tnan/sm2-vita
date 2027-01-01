# unz.py <state.zip> <out dir> <name>... : zstd entries of a Play! state
import struct, subprocess, sys, zipfile
z=zipfile.ZipFile(sys.argv[1]); raw=open(sys.argv[1],'rb').read()
for n in sys.argv[3:]:
    i=z.getinfo(n); o=i.header_offset; nl,el=struct.unpack_from('<HH',raw,o+26); d=raw[o+30+nl+el:][:i.compress_size]
    out=subprocess.run(['zstd','-d','-c'],input=d,capture_output=True); assert len(out.stdout)==i.file_size,(n,len(out.stdout),out.stderr[:200])
    open(sys.argv[2]+'/'+n.replace('/','_'),'wb').write(out.stdout)
