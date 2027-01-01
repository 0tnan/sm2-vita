import re,sys,math
S=__import__('os').environ.get('TRAVAIL','/tmp')+'/' # where the runs to compare are
def rd(x):
    d={}
    for l in open(S+'%s/res.txt'%x):
        m=re.match(r'(cap_\S+): MIPS\s+(\d+)\s+ARM\s+(\d+)',l)
        if m: d.setdefault(m[1],(int(m[2]),int(m[3])-(0 if x=='a9o' else 400)))
    return d
o,n=rd(sys.argv[1]),rd(sys.argv[2])
r=sorted(((o[k][0],o[k][1],n[k][1],k) for k in o if k in n),reverse=True)
for x in r[:int(sys.argv[3]) if len(sys.argv)>3 else 12]: print('%-26s mips %7d old %7d new %7d  %.3f'%(x[3],x[0],x[1],x[2],x[2]/x[1]))
b=[x for x in r if x[0]>300]
print('sum %.3f'%(sum(x[2] for x in r)/sum(x[1] for x in r)), 'geometric mean %.3f'%math.exp(sum(math.log(x[2]/x[1]) for x in b)/len(b)))
