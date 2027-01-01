"""lists75.py <log> [n] : what consecutive lists hold ([LIST] lines, SM2_LISTLOG=1 on the Mac)"""
import sys
L=[l for l in open(sys.argv[1],errors='replace') if l.startswith('[LIST]')]
out=[]
for l in L[:int(sys.argv[2]) if len(sys.argv)>2 else 60]:
    h,b=l.split(':',1); parts=[x.split('/') for x in b.split()]
    qw=sum(int(x[3]) for x in parts); pr=sum(int(x[2]) for x in parts)
    out.append(f'{h[7:]}:{len(parts)}p/{pr}/{qw//1000}k')
print(len(L),'lists:',' '.join(out))
