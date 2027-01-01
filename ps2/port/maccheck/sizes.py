import os,glob,sys
for n in sys.argv[1:]:
    r=[]
    for k in '123':
        fs=sorted(glob.glob('ld-%s%s/s*.png'%(n,k)),key=lambda f:int(os.path.basename(f)[1:-4]))
        if fs: r.append(''.join('.' if os.path.getsize(f)<60000 else '#' for f in fs))
    print('%-8s'%n,' '.join(r))
