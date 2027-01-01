#!/bin/zsh
# tours.sh <tag> <tag>... : scenes that all these tours have, ms for an image and time of each thread, with the means
cd "$(dirname "$0")"; python3 -I - $@ <<'P'
import sys,re,glob,os
T=sys.argv[1:]; R={}
for t in T:
    for f in glob.glob(f'{t}-*-1/log.txt'):
        s=f.split('/')[0][len(t)+1:-2]; m=re.search(r'\[FIXED\].*?: (\d+) images.*? s: ([\d.]+) ms.*?image: (.*)',open(f,errors='replace').read())
        if m:
            d=dict(zip(m[3].split()[::2],map(float,m[3].split()[1::2]))); g=re.findall(r'slowest 1 %: ([\d.]+), 5 %: ([\d.]+)',open(f,errors='replace').read())
            R[t,s]=[float(m[2]),d['emu'],d['vif1'],d['vif2'],d['gs'],d['gs']+d['spu']+d['iop'],float(g[-1][0]) if g else 0,float(g[-1][1]) if g else 0]
S=sorted({s for t,s in R if all((u,s) in R for u in T)}); print('%-13s'%'scene',' | '.join('%-46s'%(t+': total emu vif1 vif2 gs core1 1% 5%') for t in T))
f=lambda v:'%5.1f %5.1f %5.1f %5.1f %5.1f %5.1f %4.1f %4.1f'%tuple(v)
for s in S: print('%-13s'%s,' | '.join('%-46s'%f(R[t,s]) for t in T))
if S: print('%-13s'%('MEAN of %d'%len(S)),' | '.join('%-46s'%f([sum(R[t,s][k] for s in S)/len(S) for k in range(8)]) for t in T))
P
