"""Is every register on which eecheck finds a difference dead for eelive.py at the return of the function?
    <gendir>/eecheck caps/caps*/cap_*.in.gz > check.txt ; python3 -I livecheck.py ../disc/SLES_523.72 check.txt
One is expected: r15 of 003D9188 (a temporary that only functions reading a register nobody wrote look at)."""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from eelive import *
from eecfg import Program, load_dyn
p=Program(sys.argv[1]); p.all_functions(load_dyn()); L=Live(p)
# what the exits of a function give back really: its own set
name=None; f=None; bad=Counter(); ok=0; ex={}
M={'lo':'lo','hi':'hi','lo1':'lo1','hi1':'hi1','fpacc':'facc','FPU':'fcc'}
for l in open(sys.argv[2]):
    if not l.startswith(' '):
        m=re.search(r': ([0-9A-F]{8}),',l)
        if m: name=l.split(':')[0].split('/')[-1]; f=int(m.group(1),16)
        continue
    k=l.split()[0]; k=M.get(k,k)
    if k not in BIT: continue
    if everything(L.back[f])&BIT[k]: bad[(name,k)]+=1; ex[(name,k)]=l.strip()
    else: ok+=1
print('differences on registers that are dead at the return:',ok,'| on live ones:',len(bad))
for k in list(bad)[:40]: print(k, 'taken' if int(k[0][4:12],16) in L.taken else '', ex[k])
