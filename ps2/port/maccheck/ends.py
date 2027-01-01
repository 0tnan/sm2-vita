import re,sys
# last [CHECK] vblank before the picture stops being the loading screen
for n in sys.argv[1:]:
    r=[]
    for k in '123':
        try: t=open('ld-%s%s/log.txt'%(n,k),errors='replace').read()
        except OSError: continue
        v=[(int(a),int(b),int(c)) for a,b,c in re.findall(r'vblank (\d+), (\d+) images: per image \d+ draws, \d+ scenes, (\d+) vertices',t)]
        j=[v[i][0] for i in range(1,len(v)) if v[i][2]>70000]
        r.append((j[0] if j else None,v[-1][0]))
    print('%-9s first heavy picture at vblank, last vblank:'%n,r)
