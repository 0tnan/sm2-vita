# fam72.py <sym> <run> <thread[+thread]> : ms for an image by family of work, and the functions of each
import sys,struct,re,bisect,collections
sym,r1,th=sys.argv[1:4]
S=[]; lo=None
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
    if len(p)==3 and p[0] and p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]
log=open(r1+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo
ms=float(re.search(r'\[FIXED\].*? s: ([\d.]+) ms',log)[1]); b=open(r1+'/profil.bin','rb').read(); cnt=struct.unpack('<5I',b[:20]); o=20; c=collections.Counter()
for t,n in enumerate(cnt):
    raw=struct.unpack('<%dI'%(2*n),b[o:o+8*n]); o+=8*n
    if ('emu','vif1','gs','vif2','spu')[t] not in th.split('+'): continue
    for i in range(n):
        a=(raw[2*i]&~1)-slide
        c[S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<=A[-1]+0x4000 else '(system)']+=ms/n
F=[('waiting','sceKernelDelay|[(]system[)]|CWorkerThread|CSleeper|sceKernel|pte_|pthread|steady_clock|sched'),
('VU1 programs on the CPU','^vu_|batch|c0f58|c10f8|vu_slow|skel|clip'),
('model for the GPU','HostModel|Find$|Find[(]|BoxModel|SceneDraw|SendBatches|WriteGpuMesh|HostVu1|HostMesh|ReceiveModel|SkipKnown|ReadPiece|Scene|Box|Model'),
('textures and palettes','HashContent|HashImage|FeedImage|IsSameMemory|ChunkHash|PostData|IsKnown|Upload'),
('GIF, strips','CGIF|GpuStrip|SubmitWriteBuffer|PassOn|WriteBuffer|CGSHandler|vu_kick|XgKick'),
('DMA and VIF','CVif|Dmac|DMAC|VifFast|CVpu|CSubSystem|CDMA|memcpy|OnVif|Twin')]
g=collections.defaultdict(collections.Counter)
for k,v in c.items():
    for n,p in F:
        if re.search(p,k): g[n][k]+=v; break
    else: g['other'][k]+=v
print('%s %s: an image %.1f ms'%(r1,th,ms))
for n,d in sorted(g.items(),key=lambda x:-sum(x[1].values())):
    print('%6.2f %s: %s'%(sum(d.values()),n,', '.join('%s %.2f'%(re.sub(r'\(.*|<.*','',k)[-34:] or k,v) for k,v in d.most_common(12))))
