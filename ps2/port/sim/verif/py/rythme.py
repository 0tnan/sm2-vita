# rythme.py <log> : images/s for each stretch between two changes of the settings, and how often it sits at 50/3 exactly
import re,sys
t=open(sys.argv[1],errors='replace').read()
sp=[(float(a),float(i),int(d)) for a,v,i,d in re.findall(r'^\s*([\d.]+) \[STAT\] speed ([\d.]+) vblank/s, ([\d.]+) images/s.*?: (\d+) draws',t,re.M)]
ch=[(float(a),b) for a,b in re.findall(r'^\s*([\d.]+) \[MENU\] saved: (.*)$',t,re.M)]
sl={round(float(a)):int(w) for a,w in re.findall(r'^\s*([\d.]+) \[STAT\] cores: emu \d+ %:[^|]*?wait time (\d+)',t,re.M)}
ch=[(0,'start')]+ch+[(1e9,'')]
for (a,c),(b,_) in zip(ch,ch[1:]):
    q=[s for s in sp if a+6<s[0]<b and s[2]>300]
    if len(q)<3: continue
    w=[v for k,v in sl.items() if a+6<k<b]
    print('%6.0f-%-6.0f %4.1f images/s | at 16.5-16.9: %3.0f %% | over 20.3: %3.0f %% | asleep %4.1f %% | %s'%(q[0][0],q[-1][0],sum(s[1] for s in q)/len(q),100*sum(16.45<=s[1]<=16.95 for s in q)/len(q),100*sum(s[1]>20.3 for s in q)/len(q),sum(w)/max(1,len(w)),c))
