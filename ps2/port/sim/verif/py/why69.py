# why69.py <run> <sym> <dis> : what the game's code waits for on the console. Samples (where the thread is) against executions (simulator), by place in the line and by kind of instruction
import sys,struct,re,bisect,collections,pickle,os
runs=sys.argv[3:]; sym,dis=sys.argv[1:3]
S=[]; lo=None
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
    if len(p)==3 and p[0] and p[2].startswith('LoadOptions('): lo=int(p[0],16)&~1
S.sort(); A=[a for a,_ in S]
nm=lambda a:S[bisect.bisect_right(A,a)-1][1]
X={}
for l in open(dis):
    if len(l)>10 and l[8]==':':
        p=l[9:].strip().split('\t'); X[int(l[:8],16)]=(re.sub(r'\.w$|\.n$','',p[0]),(p[1] if len(p)>1 else '').split(';')[0].split('@')[0].strip())
keys=sorted(X); prev={b:a for a,b in zip(keys,keys[1:])}
def kind(m,o):
    if m[:4] in('vldr','vld1','vldm'): return 'neon load'
    if m[:4] in('vstr','vst1','vstm'): return 'neon store'
    if m[:3] in('ldr','ldm') : return 'load stack' if '[sp' in o else 'load'
    if m[:3] in('str','stm') and not m.startswith('stmdb'): return 'store stack' if '[sp' in o else 'store'
    if m.startswith('pop') or m.startswith('push') or m.startswith('stmdb') or m[:4] in('vpus','vpop'): return 'push/pop'
    if m in('bl','blx') : return 'call'
    if m=='bx' : return 'return'
    if m.startswith('b') and not m.startswith('bic') and not m.startswith('bf') or m.startswith('cb') or m.startswith('tb'): return 'branch'
    if m.startswith('vmrs'): return 'vmrs'
    if m.startswith('vmov') and re.match(r'r\d|ip|lr|sl|fp',o): return 'vmov to arm'
    if m.startswith('vmov'): return 'vmov'
    if m.startswith('v'): return 'fp/neon'
    return 'alu'
tot=0; line=collections.Counter(); K=collections.Counter(); P=collections.Counter(); first=collections.Counter(); ins=collections.Counter(); pp=collections.Counter()
for d in runs:
    log=open(d+'/log.txt',errors='replace').read(); slide=(int(re.search(r'main at 0x([0-9a-f]+)',log)[1],16)&~1)-lo
    b=open(d+'/profil.bin','rb').read(); n=struct.unpack('<5I',b[:20])[0]; raw=struct.unpack('<%dI'%(2*n),b[20:20+8*n])
    for i in range(n):
        a=(raw[2*i]&~1)-slide
        if a<A[0] or a>A[-1]: continue
        if not nm(a).startswith('f_') or a not in X: continue
        tot+=1; line[(a&31)//4]+=1; q=prev.get(a)
        straight=q is not None and nm(q)==nm(a) and not(X[q][0] in('b','bx') )
        fl=(a>>5)!=((q or 0)>>5)
        if fl: first['first instruction of its line']+=1
        else: K[kind(*X[a])]+=1; P[kind(*X[q])]+=1; pp[(X[q][0],X[a][0])]+=1
print('samples in the game code',tot)
print('place in the line (4 bytes each):',' '.join('%.1f'%(100*line[i]/tot) for i in range(8)))
for k,c in first.items(): print('%s: %.1f %%'%(k,100*c/tot))
t=sum(K.values())
print('others, by the instruction at the place, and by the one before it:')
for k in sorted(set(K)|set(P),key=lambda k:-P[k]): print('   %-13s at %5.1f %%   before %5.1f %%'%(k,100*K[k]/tot,100*P[k]/tot))
