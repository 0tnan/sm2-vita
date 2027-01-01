import sys
def rd(p): return [l.strip() for l in open(p) if l.strip()]
a,b=rd(sys.argv[1]),rd(sys.argv[2]); m=min(len(a),len(b)); d=[i for i in range(m) if a[i]!=b[i]]
print(sys.argv[1].split('/')[-1],sys.argv[2].split('/')[-1],'compared',m,'differ',len(d),d[:12])
