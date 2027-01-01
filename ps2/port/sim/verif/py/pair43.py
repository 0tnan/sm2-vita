import re,sys
L=open(sys.argv[1],errors='replace').read().splitlines()
B=[];off=False
for l in L:
    if 'WITHOUT the city these 5 s' in l: off=True
    m=re.search(r'^\s*([\d.]+) \[STAT\] speed ([\d.]+) vblank/s, ([\d.]+) images/s.*?(\d+) draws.*?(\d+) vertices',l)
    if m: B.append(dict(t=float(m[1]),sp=float(m[2]),i=float(m[3]),v=int(m[5]),off=off)); off=False
    m=re.search(r'\[STAT\] cores: emu (\d+) %: (.*?) \| vif1 (\d+) %.*? \| gs (\d+) %.*?idle (\d+) commands (\d+) vertices (\d+) upload (\d+) texture (\d+) present (\d+) \| vif2 (\d+)',l)
    if m and B:
        b=B[-1]; e=dict(zip(*(lambda w:(w[0],w[1]))(([x[0].strip() for x in re.findall(r'([A-Za-z ]+?) (\d+)',m[2])],[int(x[1]) for x in re.findall(r'([A-Za-z ]+?) (\d+)',m[2])]))))
        b['emu']=int(m[1]);b['e']=e;b['vif1']=int(m[3]);b['gs']=int(m[4]);b['vif2']=int(m[11])
P=[]
for k,b in enumerate(B):
    if not b['off'] or 'emu' not in b: continue
    n=[B[j] for j in(k-1,k+1) if 0<=j<len(B) and not B[j]['off'] and B[j]['v']>40000 and 'emu' in B[j]]
    if len(n)<2: continue
    P.append((b,n))
def ms(b,p): return 10*p/b['i']
print(' t     without  with(before,after) | emu ms without/with  EE  IOP')
A=[]
for b,n in P:
    w=sum(x['i'] for x in n)/2
    f=lambda key:(ms(b,b['e'].get(key,0)),sum(ms(x,x['e'].get(key,0)) for x in n)/2)
    row=(b['i'],w,ms(b,b['emu']),sum(ms(x,x['emu']) for x in n)/2,*f('EE'),*f('IOP'),*f('SPU'),b['v'],sum(x['v'] for x in n)/2)
    A.append(row); print('%6.0f'%b['t'],' '.join('%7.1f'%x for x in row))
print('mean  ',' '.join('%7.1f'%(sum(r[i] for r in A)/len(A)) for i in range(len(A[0]))))
print(sorted(round(r[0],1) for r in A))
