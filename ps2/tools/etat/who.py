import sys
A=sys.argv; sys.argv=[A[0],A[1]]
exec(open(__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)),'sdis.py')).read().split("if __name__")[0])
# who.py <ram> <global> : functions that read or write it, with the values written
for b,(n,c,l) in sorted(F.items()):
    D=dis(c,l); o=[]
    for i,(k,w,x) in enumerate(D):
        if '[%s]'%A[2] in x: o.append('%s%X%s'%('W' if w>>8==0x39 else 'r',k,'='+D[i-1][2] if w>>8==0x39 and i else ''))
        elif x==A[2]: o.append('call%X'%k)
    if o: print(n,' '.join(o))
print('running:'); 
