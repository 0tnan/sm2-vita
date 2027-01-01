import re,sys,collections
L=open(sys.argv[1],errors='replace').read().splitlines()
R=[]
for i,l in enumerate(L):
    m=re.search(r'^\s*([\d.]+) \[SLOW\] (\d+) ms( WITHOUT the city)?: (.*)',l)
    if not m: continue
    d={'t':float(m[1]),'ms':int(m[2]),'off':bool(m[3])}
    parts=m[4].split(' | ')
    for p in parts:
        w=p.split()
        if w[0] in('emu','vif1','vif2','gs','gpu'):
            d[w[0]]=int(w[1])
            for a,b in zip(w[2::2],w[3::2]): d[w[0]+'.'+a]=int(b)
        elif 'vertices,' in p:
            for n,k in re.findall(r'(\d+) (vertices|draws|textures|models made|blocks compiled|KB asked)',p): d[k]=int(n)
            for k,n in re.findall(r'(stores emptied|textures dropped) (\d+)',p): d[k]=int(n)
    g=L[i+1] if i+1<len(L) else ''
    if '[SLOW] game' in g: d['game']=g.split('samples: ')[1]; d['ns']=int(re.search(r'of (\d+) samples',g)[1])
    R.append(d)
for off in (False,True):
    Q=[r for r in R if r['off']==off]
    if not Q: continue
    print('WITHOUT' if off else 'with',len(Q),'mean ms',sum(r['ms'] for r in Q)/len(Q))
    keys=collections.Counter(k for r in Q for k,v in r.items() if isinstance(v,int) and k not in('ms','off','ns'))
    print('  '+'  '.join(f"{k} {sum(r.get(k,0) for r in Q)/len(Q):.0f}" for k in keys))
# who explains: the biggest component of emu, over a usual image
base={'EE':45,'IOP':8,'SPU':2,'IPU':0,'other':4,'wait-vif':0,'wait-gs':3,'wait-time':3}
c=collections.Counter(); t=collections.Counter()
for r in R:
    ex={k:r.get('emu.'+k,0)-b for k,b in base.items()}
    k=max(ex,key=ex.get)
    if r.get('emu',0)<0.75*r['ms']: k='not emu:'+max(('gs','vif1','vif2','gpu'),key=lambda s:r.get(s,0))
    c[k]+=1; t[k]+=r['ms']-68
print('main cause (count, ms over the usual):',[(k,n,t[k]) for k,n in c.most_common()])
print('with blocks compiled:',sum(1 for r in R if r.get('blocks compiled',0)>2),' disc>200KB:',sum(1 for r in R if r.get('KB asked',0)>200),' >30 textures:',sum(1 for r in R if r.get('textures',0)>30))
print('worst:')
for r in sorted(R,key=lambda r:-r['ms'])[:22]:
    print(r['t'],r['ms'],'off' if r['off'] else '',{k.replace('emu.',''):v for k,v in r.items() if k.startswith('emu.')},'vif',r.get('vif1'),r.get('vif2'),'gs',r.get('gs'),'gpu',r.get('gpu'),'tex',r.get('textures'),'blk',r.get('blocks compiled'),'disc',r.get('KB asked'),'|',' '.join(r.get('game','').split()[:0]))
