# pref136.py <run> <sym> : the functions of the game that hold pref instructions (from gen/), with what they take on the main thread
import sys,re,glob,subprocess,collections
run,sym=sys.argv[1:3]; t=subprocess.run(['python3','-I','sim/verif/py/top125.py',run,sym,'emu','6000'],capture_output=True,text=True).stdout.split('\n')
ms={}
for l in t[1:]:
    m=re.match(r'\s+([\d.]+) ms  (\S+)',l)
    if m: ms[m[2]]=ms.get(m[2],0)+float(m[1])
n=collections.Counter(); kinds=collections.Counter(); ex={}
for f in sorted(glob.glob('gen/ee_code*.c')):
    cur=None
    for l in open(f):
        m=re.match(r'(?:\w+ )+\*?(f_[0-9A-F]{8})\(',l)
        if m: cur=m[1]
        m=re.search(r'/\* ([0-9A-F]{8}) pref (\S+), (-?\d+)\((\w+)\)',l)
        if m: n[cur]+=1; kinds[m[2]]+=1; ex.setdefault(cur,[]).append(m[1])
print('pref in',len(n),'functions,',sum(n.values()),'in all; hints',dict(kinds))
print('time of these functions: %.2f ms of the image'%sum(ms.get(k,0) for k in n))
for k in sorted(n,key=lambda k:-ms.get(k,0))[:30]: print('%6.2f ms %3d %s %s'%(ms.get(k,0),n[k],k,' '.join(ex[k][:4])))
