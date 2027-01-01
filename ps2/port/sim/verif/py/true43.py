import re,sys,collections
exec(open(sys.argv[0].replace('true43','slow43')).read().split("for off in")[0])
# blocks: images, longest gap (exact, measured by the drawing thread), entries
B=[];off=False
for l in L:
    if 'WITHOUT the city these 5 s' in l: off=True
    m=re.search(r'^\s*([\d.]+) \[STAT\] speed ([\d.]+) vblank/s, ([\d.]+) images/s.*?(\d+) vertices',l)
    if m: B.append(dict(t=float(m[1]),i=float(m[3]),v=int(m[4]),off=off)); off=False
    m=re.search(r'longest time without a new image: (\d+) ms',l)
    if m and B: B[-1]['long']=int(m[1])
for r in R:
    b=min((b for b in B if b['t']<=r['t']+0.01),key=lambda b:r['t']-b['t']); b.setdefault('r',[]).append(r); r['b']=b
for off in (0,1):
    Q=[b for b in B if b['off']==off and b['v']>=20000 and 'long' in b and b['t']>38]
    n=sum(b['i']*5.27 for b in Q)
    W=[];cau=collections.Counter();single=[]
    for b in Q:
        rs=b.get('r',[])
        # merged = longer than the exact longest gap, or more than 1.7 times the vertices of an image of its block
        good=[r for r in rs if r['ms']<=b['long']+2 and r.get('vertices',0)<1.7*b['v']]
        ms=[r['ms'] for r in good]
        if not any(abs(m-b['long'])<=2 for m in ms): ms.append(b['long'])
        W+=ms; single+=good
    W.sort(reverse=True); k=round(n/100)
    print('WITHOUT' if off else 'with','blocks',len(Q),'images %.0f'%n,'mean %.1f'%(sum(b['i'] for b in Q)/len(Q)),'| 1%% = %d: %.0f ms -> %.1f images/s'%(k,sum(W[:k])/k,1000*k/sum(W[:k])),'| over 100:',sum(w>100 for w in W),'over 150:',sum(w>150 for w in W),'over 200:',sum(w>200 for w in W),W[:12])
    if single:
        keys=('ms','emu','emu.EE','emu.IOP','emu.SPU','emu.other','emu.wait-gs','emu.wait-time','vif1','vif2','gs','gs.idle','gs.commands','gs.vertices','gs.upload','gs.texture','gs.present','gpu','vertices','draws','textures','models made','blocks compiled','KB asked')
        print('  true single slow images',len(single),' '.join(f"{k} {sum(r.get(k,0) for r in single)/len(single):.0f}" for k in keys))
        c=collections.Counter(max(('emu','vif1','vif2','gs','gpu'),key=lambda s:r.get(s,0)) for r in single); print('  longest stage',c)
        big=sorted(single,key=lambda r:-r['ms'])[:14]
        for r in big: print('   ',r['t'],r['ms'],{k.replace('emu.',''):v for k,v in r.items() if k.startswith('emu.')},'vif',r['vif1'],r['vif2'],'gs',r['gs'],'gpu',r['gpu'],'v',r['vertices'],'/',r['b']['v'],'tex',r['textures'],'models',r['models made'],'blk',r['blocks compiled'],'disc',r['KB asked'],'|',r.get('game','')[:150])
