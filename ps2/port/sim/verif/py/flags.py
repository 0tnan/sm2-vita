import sys,struct
d=open(sys.argv[1],'rb').read()
ph=struct.unpack_from('<I',d,28)[0]; n=struct.unpack_from('<H',d,44)[0]
S=[struct.unpack_from('<8I',d,ph+32*i) for i in range(n)]
def off(a):
    for t,o,v,p,f,m,fl,al in S:
        if t==1 and v<=a<v+f: return o+a-v
u=lambda a:struct.unpack_from('<I',d,off(a))[0]
s=lambda a:d[off(a):off(a)+60].split(b'\0')[0].decode('latin1')
print([(i,s(u(0x6086A0+4*i))) for i in range(145)])
print([(i,s(u(0x608B90+4*i)),u(0x608C28+4*i)) for i in range(38)])
# calls of 0x432688 with a constant
t=[x for x in S if x[0]==1][0]
code=d[t[1]:t[1]+t[4]]; base=t[2]
WANT={int(x) for x in sys.argv[2:]}
jal=0x0C000000|(0x432688>>2)
for i in range(0,len(code)-4,4):
    if struct.unpack_from('<I',code,i)[0]==jal:
        for k in (4,-4,-8,-12,-16):
            w=struct.unpack_from('<I',code,i+k)[0]
            if w>>16 in (0x2405,0x3405):
                if not WANT or (w&0xFFFF) in WANT: print(hex(base+i),w&0xFFFF,end=' ; ')
                break
