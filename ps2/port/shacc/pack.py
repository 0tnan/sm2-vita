"""pack.py <folder of .gxp> <out> : all the programs of the GPU in one file, read at the start (LoadShader, ../src/gxm_core.cpp):
"SHDR", how many, then for each its name (48 bytes, without .gxp), where it is and its size; the programs, each at a multiple of 16"""
import sys,os,struct
F=sorted(f for f in os.listdir(sys.argv[1]) if f.endswith('.gxp') and f[0]!='.'); head=b''; data=b''; start=(8+56*len(F)+15)&~15
for f in F:
    d=open(os.path.join(sys.argv[1],f),'rb').read(); n=f[:-4].encode(); assert len(n)<48 and d[:3]==b'GXP',f
    head+=struct.pack('<48sII',n,start+len(data),len(d)); data+=d+bytes(-len(d)&15)
b=(b'SHDR'+struct.pack('<I',len(F))+head).ljust(start,b'\0')+data
if not os.path.exists(sys.argv[2]) or open(sys.argv[2],'rb').read()!=b: open(sys.argv[2],'wb').write(b)
print(len(F),'programs,',len(b)>>10,'KB')
