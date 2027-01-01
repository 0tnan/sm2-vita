import sys
a,b=[open(x).read().split('\n')[:-1] for x in sys.argv[1:3]]; n=min(len(a),len(b)); d=[i for i in range(n) if a[i]!=b[i]]
print(n,'pictures,',len(d),'differ','' if not d else 'first %d'%d[0])
