# cat45.py <run folder> [sym] : the profile by kind of work, in ms for an image
import sys,struct,re,bisect,collections
exec(open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0].replace("only=","only0="))
ms=float(re.findall(r'the longest one [\d.]+ of ([\d.]+)',log)[-1])
def kind(t,s,pc):
    if s is None:
        p=pc>>20
        return 'system (waiting or not)' if p>=0xE00 else 'code made at run time'
    if re.match(r'f_[0-9A-F]{8}',s): return 'the game (translated)'
    if s.startswith('ee_') or s in('run',): return 'support of the translated code'
    if re.match(r'(b|blk|iop)_?[0-9A-F]{6,8}',s): return 'IOP code'
    if s.startswith('vu_') or s.startswith('c0f58') or s.startswith('c10f8') or s=='batch' : return 'VU1 programs'
    if s.startswith('sce'): return 'system call '+s
    if 'Iop' in s: return 'IOP system'
    for k in ('CGSH_Gxm','CGSHandler','GsSwizzle','CGIF','CVif','VifFast','CVpu','Dmac','CDMAC','CEeExecutor','CSubSystem','CPS2OS','CPS2VM','CMipsExecutor','CGenericMipsExecutor','CMIPS','CIPU','CINTC','CTimer','CSIF','sceGxm','CPixelIndexor','Jitter'): 
        if k in s: return k
    return 'other: '+s[:50]
o=20
for t,n in enumerate(cnt):
    raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n]); o+=8*n
    c=collections.Counter(kind(t,name(raw[2*i]&~1),raw[2*i]) for i in range(n))
    print('==',names[t],'%.1f ms for an image'%ms); print('   '+'; '.join('%s %.1f'%(k,v*ms/n) for k,v in c.most_common(22) if v*ms/n>0.1))
