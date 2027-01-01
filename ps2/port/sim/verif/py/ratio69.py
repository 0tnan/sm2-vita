# ratio69.py <sim run> <sym> <elf> : ARM instructions run for each EE instruction, by function of the game (needs EE instruction counts: gen/ee_code*.c "n" comments absent -> uses blocks of the ELF)
import sys,struct,bisect,collections,re,subprocess
R,sym,elf=sys.argv[1:4]; S=[]
for l in open(sym,errors='replace'):
    p=l.rstrip('\n').split(' ',2)
    if len(p)==3 and p[0] and p[1] in 'tTwW': S.append((int(p[0],16)&~1,p[2]))
S.sort(); A=[a for a,_ in S]; nm=lambda a:S[bisect.bisect_right(A,a)-1][1] if A[0]<=a<0xA0000000 else 'jit'
f=open(R+'/prof1.bin','rb').read(); vb,nt=struct.unpack_from('<2I',f); o=8; best=None
for _ in range(nt):
    tid,nb=struct.unpack_from('<2I',f,o); o+=8; L={}
    for _ in range(nb):
        a,sz,c=struct.unpack_from('<3I',f,o); code=f[o+12:o+12+(sz&~1)]; o+=12+(sz&~1); L[a&~1]=(sz,c,code)
    if any(nm(a).startswith('f_') for a in list(L)[:200]) and (best is None or len(L)>len(best)): best=L
X={}
for l in open(elf): # objdump -d --no-show-raw-insn
    if len(l)>10 and l[8]==':':
        p=l[9:].strip().split('\t')
        X[int(l[:8],16)]=(p[0],(p[1] if len(p)>1 else '').split(';')[0].split('@')[0])
keys=sorted(X)
M=collections.Counter(); F=collections.Counter(); T=0; K=collections.Counter()
for a,(sz,c,code) in best.items():
    n=nm(a)
    if not n.startswith('f_'): continue
    k=bisect.bisect_left(keys,a)
    while k<len(keys) and keys[k]<a+(sz&~1):
        m,ops=X[keys[k]]; k+=1; m=re.sub(r'\.w$|\.n$','',m)
        T+=c; F[n]+=c
        base=re.sub(r'(eq|ne|lt|ge|gt|le|hi|ls|cs|cc|mi|pl|hs|lo)$','',m) if m not in('cmp','teq','bne') else m
        cat='other'
        if m.startswith('ldr') or m.startswith('str') or m.startswith('vldr') or m.startswith('vstr') or m.startswith('vld1') or m.startswith('vst1') or m[:3] in('ldm','stm') or m[:4] in('vldm','vstm'):
            cat=('load' if 'ld' in m else 'store')+(' stack' if '[sp' in ops else ' lit' if '[pc' in ops else ' state' if re.search(r'\[r(%s)'%'10|fp|r11',ops) else ' mem')
        elif m.startswith('push') or m.startswith('pop') or m.startswith('vpush') or m.startswith('vpop'): cat='push/pop'
        elif m[0]=='b' and not m.startswith('bic') and not m.startswith('bf'): cat='call' if m in('bl','blx') else 'branch'
        elif m.startswith('cb') : cat='branch'
        elif m.startswith('v'): cat='fp '+re.split(r'\.',m)[0]
        elif m.startswith('mov') or m.startswith('mvn'): cat='mov'
        elif m.startswith('it'): cat='it'
        elif m[:3] in('cmp','cmn','tst','teq'): cat='cmp'
        elif m.startswith('bic') or m.startswith('ubfx') or m.startswith('and') or m.startswith('bf'): cat='bits'
        else: cat='alu '+base
        K[cat]+=c
print(R,'game: %.0f k instructions a vblank'%(T/vb/1000))
for k,c in K.most_common(46): print('  %5.1f %%  %s'%(100*c/T,k))
