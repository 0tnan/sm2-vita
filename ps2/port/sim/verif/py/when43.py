import re,sys,collections
exec(open(sys.argv[0].replace('when43','slow43')).read().split("for off in")[0])
# time of the log blocks: first and last line of each burst
T=[float(m[1]) for l in L if (m:=re.match(r'\s*([\d.]+) \[',l))]
bursts=[];s=p=T[0]
for t in T[1:]:
    if t-p>1.0: bursts.append((s,p)); s=t
    p=t
bursts.append((s,p))
d=[b-a for a,b in bursts if a>40]
d.sort(); print('bursts',len(d),'length ms: median %.0f max %.0f'%(1000*d[len(d)//2],1000*d[-1]))
gaps=[b[0]-a[0] for a,b in zip(bursts,bursts[1:])]; print('period median',sorted(gaps)[len(gaps)//2])
# lines per burst
