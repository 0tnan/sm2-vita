"""pool79.py <sym> <thread> <n> <run>... : own time of the functions over several profiles of the same program, with the running total"""
import subprocess,sys,re,collections,os
sym,th,n=sys.argv[1:4]; T=collections.Counter(); runs=sys.argv[4:]
for r in runs:
    o=subprocess.run([sys.executable,'-I',os.path.dirname(os.path.abspath(__file__))+'/prof45.py',r,sym,th,'100000'],capture_output=True,text=True).stdout.split('-- system calls')[0]
    for l in o.splitlines():
        m=re.match(r'\s+([\d.]+) %\s+(\S.*)$',l)
        if m: T[m[2]]+=float(m[1])/len(runs)
s=0
for i,(k,v) in enumerate(T.most_common(int(n))): s+=v; print('%3d %5.2f %5.1f  %s'%(i+1,v,s,k[:70]))
