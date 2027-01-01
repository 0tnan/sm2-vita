import sys,struct,zlib,re,glob
S=__import__('os').environ.get('TRAVAIL','/tmp')+'/' # where the runs to compare are
def png(path,w,h,rows):
    raw=b''.join(b'\0'+r for r in rows)
    c=lambda t,d:struct.pack('>I',len(d))+t+d+struct.pack('>I',zlib.crc32(t+d))
    open(path,'wb').write(b'\x89PNG\r\n\x1a\n'+c(b'IHDR',struct.pack('>IIBBBBB',w,h,8,2,0,0,0))+c(b'IDAT',zlib.compress(raw,6))+c(b'IEND',b''))
tag=sys.argv[1]; nums=[int(x) for x in sys.argv[2:]]
cols=3; k=3; W=960//k; H=544//k; sheet=[]
ims=[]
for n in nums:
    d=open(f'{S}{tag}.{n}.raw','rb').read()
    ims.append([b''.join(d[(y*960+x)*4:(y*960+x)*4+3] for x in range(0,W*k,k)) for y in range(0,H*k,k)])
for r in range(0,len(ims),cols):
    row=ims[r:r+cols]
    while len(row)<cols: row.append([bytes(W*3)]*H)
    for y in range(H): sheet.append(b''.join(i[y] for i in row))
png(S+tag+'-sheet.png',W*cols,len(sheet),sheet)
