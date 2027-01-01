# tree45.py <elf> <sym> <run> [root function] [min %] [depth] : the time of the game's thread as a tree of calls (chaines.bin, from the stack of the C code)
import sys,struct,re,bisect,collections,subprocess,os,pickle
elf,sym,run=sys.argv[1:4]; root=sys.argv[4] if len(sys.argv)>4 else ''; least=float(sys.argv[5]) if len(sys.argv)>5 else 1.5; deep=int(sys.argv[6]) if len(sys.argv)>6 else 12
argv=list(sys.argv); src=open(__import__('os').path.dirname(__import__('os').path.abspath(__file__))+'/prof45.py').read().split("images=re")[0]; sys.argv=['x',run,sym]; exec(src); sys.argv=argv
OBJ=__import__('os').environ['HOME']+'/Documents/Projects/sm2-vita/tools/vitasdk/bin/arm-vita-eabi-objdump'
cache=elf+'.frames'
if not os.path.exists(cache) or os.path.getmtime(cache)<os.path.getmtime(elf):
    # size of each function's frame, where lr is in it, and the places just after a call
    frames={}; calls=set(); cur=None; size=lr=None; n=0
    p=subprocess.Popen([OBJ,'-d','--no-show-raw-insn','-j','.text',elf],stdout=subprocess.PIPE,text=True); after=False
    for l in p.stdout:
        m=re.match(r'^([0-9a-f]+) <(\S+)>:',l)
        if m:
            cur=int(m[1],16); frames[cur]=[0,None]; n=0; continue
        m=re.match(r'^\s*([0-9a-f]+):\t(\S+)\t?(.*)$',l)
        if not m or cur is None: continue
        a=int(m[1],16); op=m[2]; arg=m[3]; f=frames[cur]; n+=1
        if after: calls.add(a); after=False
        if op in('bl','blx'): after=True
        if op.startswith(('push','stmdb')) and (op.startswith('push') or arg.startswith('sp!')):
            r=re.search(r'\{(.*)\}',arg)[1].split(', ')
            if f[1] is None and 'lr' in r: f[1]=f[0]+4; f[0]+=4*len(r); f.append(f[0]) # lr is the last word pushed
            elif f[1] is None: f[0]+=4*len(r)
        elif op.startswith('str') and re.search(r'lr, \[sp, #-(\d+)\]!',arg) and f[1] is None: k=int(re.search(r'#-(\d+)',arg)[1]); f[1]=k; f[0]+=k
        elif op.startswith('strd') and re.search(r'lr, \[sp, #-(\d+)\]!',arg) and f[1] is None: k=int(re.search(r'#-(\d+)',arg)[1]); f[1]=k-4; f[0]+=k
        elif op=='vpush' and f[1] is not None and n<60:
            r=re.search(r'\{(.*)\}',arg)[1]; w=re.match(r'([ds])(\d+)(?:-[ds](\d+))?',r); k=(int(w[3])-int(w[2])+1 if w[3] else len(r.split(',')))*(8 if w[1]=='d' else 4)
            f[0]+=k; f[1]+=0; f.append('v%d'%k)
        elif op.startswith('sub') and re.match(r'sp, (sp, )?#(\d+)',arg) and f[1] is not None and len([x for x in f[2:] if isinstance(x,str) and x[0]=='s'])==0:
            k=int(re.match(r'sp, (?:sp, )?#(\d+)',arg)[1]); f[0]+=k; f.append('s%d'%k)
    pickle.dump((frames,calls),open(cache,'wb'))
frames,calls=pickle.load(open(cache,'rb'))
b=open(run+'/chaines.bin','rb').read(); w=struct.unpack('<%dI'%(len(b)//4),b)
def fn(a): # address in the elf -> start of its function
    i=bisect.bisect_right(A,a)-1
    return A[i] if i>=0 else None
def frame(f):
    x=frames.get(f)
    return (x[0],x[0]-4) if x and x[1] is not None else None # lr is the highest word: pushed first, with the highest number
INC=collections.Counter(); SUB=collections.defaultdict(collections.Counter)
T=collections.Counter(); K=collections.defaultdict(set); own=collections.Counter(); i=0; total=0; broken=0; skipped=0
while i+5<=len(w):
    assert w[i]==0xFFFFFFFF
    pc,lr,sp,n=w[i+1]-slide,w[i+2]-slide,w[i+3],w[i+4]; P={w[i+5+2*k]:w[i+6+2*k]-slide for k in range(n)}; i+=5+2*n
    at=fn(pc&~1); 
    if at is None: skipped+=1; continue
    chain=[at]; off=0; first=True; ok=True
    while True:
        fr=frame(at); nxt=None
        if fr and (off+fr[1]) in P and ((P[off+fr[1]]&~1) in calls): nxt=P[off+fr[1]]; off+=fr[0]
        elif first and ((lr&~1) in calls): nxt=lr
        elif first: # in the middle of a prologue or in a leaf: the nearest return address
            for o in sorted(P):
                if (P[o]&~1) in calls and o<256: nxt=P[o]; off=o+4; break
        first=False
        if nxt is None: break
        at=fn(nxt&~1); chain.append(at)
        if len(chain)>60: break
    chain.reverse(); names=[name(x+slide) for x in chain]
    if 'sceKernelDelayThread' in names[-1] or 'usleep' in names: continue
    total+=1
    g=[x for x in names if x.startswith('f_')]
    if g and total>0:
        INC['(game)']+=1
        for j,x in enumerate(g):
            if x not in g[:j]: INC[x]+=1; SUB[x][g[-1]]+=1
    if root and root!='all':
        k=[j for j,x in enumerate(names) if x==root]
        if not k: continue
        names=names[k[0]:]
    path=()
    for x in names: 
        q=path+(x,); K[path].add(q); path=q; T[q]+=1
    own[path]+=1
print('%d samples'%total)
def show(path,d):
    for q in sorted(K[path],key=lambda q:-T[q]):
        if 100*T[q]/total<least or d>deep: break
        print('%s%5.1f %% (%4.1f alone)  %s'%('  '*d,100*T[q]/total,100*own[q]/total,q[-1])); show(q,d+1)
if root=='all':
    import math
    print('%5.1f %% game'%(100*INC['(game)']/total))
    for x,k in INC.most_common(int(least) if least>10 else 90):
        if x=='(game)': continue
        c=SUB[x]; top=c.most_common(6); acc=0; n90=0
        for _,v in c.most_common():
            acc+=v; n90+=1
            if acc>=.9*k: break
        print('%5.1f %%  %s  alone %.1f  90%% of it in %d functions: %s'%(100*k/total,x,100*c[x]/total,n90,' '.join('%s %.1f'%(y[2:],100*v/total) for y,v in top)))
else: show((),0)
