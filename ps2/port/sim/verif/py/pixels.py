# pixels.py <log> [n]: thousands of pixels for each image (SM2_PIXELS=1), the n heaviest images and what they are made of
import re,sys
im=[];cur=[0,0,0,{}]
for l in open(sys.argv[1],errors='replace'):
    m=re.match(r'\[PIXELS\] scene (\d+) target \S+ (\d+)x(\d+) covered ([\d.]+) drawn ([\d.]+)',l)
    if m: cur[0]+=float(m[4]);cur[1]+=float(m[5]);cur[2]+=1;size=m[2]+'x'+m[3];continue
    m=re.match(r'\[PIXELS\]\s+key (\w+) (.*): covered ([\d.]+) drawn ([\d.]+) K in (\d+)',l)
    if not m: continue
    if m[1]=='FFFFF' and '512x512' in m[2]: im.append(cur);cur=[0,0,0,{}];continue
    k=(size,m[1],m[2]);v=cur[3].setdefault(k,[0,0,0]);v[0]+=float(m[3]);v[1]+=float(m[4]);v[2]+=int(m[5])
n=int(sys.argv[2]) if len(sys.argv)>2 else 1
s=sorted(i[0] for i in im)
print(sys.argv[1].split('/')[-2],len(im),'images; covered K: median %.0f, max %.0f; '%(s[len(s)//2],s[-1]),'by tenth of the run:',' '.join('%.0f'%(max(i[0] for i in im[len(im)*t//10:max(len(im)*t//10+1,len(im)*(t+1)//10)])) for t in range(10)))
for i in sorted(im,key=lambda i:-i[0])[:n]:
    print('  image %d: covered %.0f drawn %.0f scenes %d'%(im.index(i),i[0],i[1],i[2]))
    for k,v in sorted(i[3].items(),key=lambda t:-t[1][0])[:7]: print('     %7.1f %7.1f %4d draws  %s'%(v[0],v[1],v[2],' '.join(k)))
