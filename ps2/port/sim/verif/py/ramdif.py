"""ramdif.py a b [c]: where two memories of the PS2 differ (runs of words, gathered by 4 KB)"""
import sys,array
A=[array.array('I',open(f,'rb').read()) for f in sys.argv[1:]]
def dif(a,b):
    out=[]
    for p in range(0,len(a),1024):
        if a[p:p+1024]!=b[p:p+1024]: out+= [i*4 for i in range(p,p+1024) if a[i]!=b[i]]
    return out
for i in range(1,len(A)):
    d=dif(A[0],A[i]); pages={}
    for x in d: pages.setdefault(x>>12,[]).append(x)
    print('%s against %s: %d words in %d pages'%(sys.argv[1].split('/')[-1],sys.argv[1+i].split('/')[-1],len(d),len(pages)))
    for p,l in sorted(pages.items())[:14]: print('   %06X: %4d words, %06X..%06X  %s'%(p<<12,len(l),l[0],l[-1],' '.join('%08X/%08X'%(A[0][x//4],A[i][x//4]) for x in l[:3])))
