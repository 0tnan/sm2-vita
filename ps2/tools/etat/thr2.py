exec(open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'threads.py')).read().split("hits=[]")[0])
import bisect
R=sorted((c,c+2*l,n,b) for b,(n,c,l) in F.items()); K=[x[0] for x in R]
def fn(x):
    i=bisect.bisect_right(K,x)-1
    return '%s +%X'%(R[i][2],x-R[i][0]) if i>=0 and R[i][0]<=x<R[i][1] else None
n=0
for i in range(0x980000//4*4//4,len(W)-8):
    x=W[i]; a=4*i
    if W[i+1]==W[i+2] and 0x1900000<W[i+1]<0x2000000 and a-0x200<W[i-1]<a and a-0x200<W[i-2]<a and a-0x200<W[i-3]<a and fn(x):
        s=W[i-3-0]; base=W[i-1]; cur=min(W[i-2],W[i-3])
        st=[]; p=u(W[i+1]-0)
        print('%08X pc %08X %-46s stack %s'%(a,x,fn(x),' '.join('%08X'%u(base+4*k) for k in range(0,min(10,(W[i-2]-base)//4)))),'| calls',[fn(u(W[i+1]+4*k)) for k in range(-4,8) if fn(u(W[i+1]+4*k))]); n+=1
print(n)
def show(a):
    p=a+0x11C; print('thread %08X pc %08X %s'%(a,u(p),fn(u(p)))); print(' stack',' '.join('%08X'%u(a+4*k) for k in range(0,24))); print(' after',' '.join('%08X'%u(p+4*k) for k in range(-8,10)))
    c=u(p+4); print(' calls',[ '%08X %s'%(u(c+4*k),fn(u(c+4*k))) for k in range(-4,8)])
for a in sys.argv[2:]: show(int(a,16))
