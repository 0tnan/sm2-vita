# drift98.py <listes.bin>... : the group and object numbers that a walk of the tags finds with what each block held the last time, against the real ones
import sys
from walk97 import load
for path in sys.argv[1:]:
    L=load(path); fl={}; off=[]; amb={}; inchain=0; starts=0; nw=0
    for n,cur in enumerate(L):
        P=cur['parts']; B=cur['blocks']; keys=[(0 if b[1]&0x10000 else b[0],b[1]&0xFFFF) for b in B]
        real={}
        for p in P: real.setdefault(p['tags']-1,[]).append(p)
        if n>20:
            g=o=0; worst=0
            for i,k in enumerate(keys):
                f=fl.get(k,(0,0)); 
                if f[0]: g+=1; o=0
                if g: o+=f[1]
                if i in real:
                    q=real[i][-1]['place']; worst=max(worst,abs(g-(q>>16)))
            off.append(worst)
        for i,k in enumerate(keys):
            r=real.get(i); f=(0,0)
            if r: isg=(r[0]['place']&0xFFFF)==0; f=(1 if isg else 0,len(r)-(1 if isg else 0)); starts+=1; inchain+=k[0]==0
            fl[k]=f; amb.setdefault(k,set()).add(f)
    off.sort(); a=[k for k,v in amb.items() if len(v)>1]
    print('%s: groups counted wrong by: half of the lists %d, 90 %% %d, most %d | parts that start in a block of the chain itself %.0f %% | keys with several meanings %d of %d (%d in the chain)'%(path.split('/')[-2],off[len(off)//2],off[int(len(off)*.9)],off[-1],100*inchain/starts,len(a),len(amb),sum(k[0]==0 for k in a)))
