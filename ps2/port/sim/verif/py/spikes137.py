# spikes137.py <elf> <sym> <run> [slow from ms: 55] [n] : what the game's thread does more in the slow images than in the others (marques.bin: one mark at each turn of the game's main loop, chaines.bin), by function, with what it calls.
# Then, for each slow image, its time and the functions that took most of what is above the usual
import sys,struct,re,bisect,collections,subprocess,os,pickle
elf,sym,run=sys.argv[1:4]; slow=float(sys.argv[4]) if len(sys.argv)>4 else 55; N=int(sys.argv[5]) if len(sys.argv)>5 else 30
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

M=[struct.unpack_from('<3I',open(run+'/marques.bin','rb').read(),o) for o in range(0,os.path.getsize(run+'/marques.bin')-11,12)]
words=[m[1] for m in M]; IM=[(M[k+1][2]-M[k][2])/1000 for k in range(len(M)-1)]
IN=[collections.Counter() for _ in M]; cnt_=[0]*len(M); i=0; skipped=0
while i+5<=len(w):
    at0=bisect.bisect_right(words,i)-1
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

    if at0<0 or at0>=len(IM): continue
    cnt_[at0]+=1
    for x in set(names): IN[at0][x]+=1
    IN[at0]['alone '+names[-1]]+=1
keep=[k for k in range(len(IM)) if cnt_[k]>4]; S_=[k for k in keep if IM[k]>=slow]; O=[k for k in keep if IM[k]<slow]
print('%d images, %.1f ms; %d of %.0f ms or more: %.1f ms, the others %.1f ms'%(len(keep),sum(IM[k] for k in keep)/len(keep),len(S_),slow,sum(IM[k] for k in S_)/max(1,len(S_)),sum(IM[k] for k in O)/len(O)))
per=sum(IM[k] for k in keep)/sum(cnt_[k] for k in keep) # ms for a sample, waits left out: those are not in cnt_
def mean(L):
    c=collections.Counter()
    for k in L: c.update(IN[k])
    return {x:v*per/max(1,len(L)) for x,v in c.items()}
a,b_=mean(S_),mean(O)
print('ms in a slow image, in another, more; with what it calls'); 
for x in sorted(a,key=lambda x:-(a[x]-b_.get(x,0)))[:N]: print('%6.1f %6.1f %+6.1f  %s'%(a[x],b_.get(x,0),a[x]-b_.get(x,0),x[:100]))
for k in sorted(S_,key=lambda k:-IM[k])[:12]:
    d=sorted(((IN[k][x]*per-b_.get(x,0),x) for x in IN[k] if not x.startswith('alone')),reverse=True)[:9]
    print('image %d %.0f ms: '%(k,IM[k])+', '.join('%s %+.0f'%(x.replace('f_00','')[:26],v) for v,x in d))
