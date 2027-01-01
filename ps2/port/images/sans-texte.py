# the picture under the text: it fades in a straight line, so two moments give the one where it would be at zero
import subprocess,sys
S=__import__('os').environ.get('TMPDIR','/tmp')+'/'
def rd(f): return subprocess.run(['ffmpeg','-v','error','-i',f,'-f','rawvideo','-pix_fmt','rgb24','-'],capture_output=True,check=True).stdout
W,H=960,544
a,b=rd(S+'titre/s05.png'),rd(S+'titre/s01.png')
X0,X1,Y0,Y1=262,702,470,514
def px(y,x,c): return (y*W+x)*3+c
idx=[px(y,x,c) for y in range(Y0,Y1) for x in range(X0,X1) for c in range(3)]
D={i:b[i]-a[i] for i in idx}
out=sum(1 for y in range(H) for x in range(0,W,3) if not(X0<=x<X1 and Y0<=y<Y1) and abs(a[px(y,x,0)]-b[px(y,x,0)])>6); print('changes outside of the text:',out)
# r such that the horizontal steps of the result no longer follow those of the text
num=den=0
for y in range(Y0,Y1):
    for x in range(X0,X1-1):
        for c in range(3):
            i=px(y,x,c); j=i+3; d=D[j]-D[i]
            if abs(d)>20: num+=(a[j]-a[i])*d; den+=d*d
r=num/den; print('r',r)
o=bytearray(a)
for i in idx:
    if abs(D[i])>2: o[i]=max(0,min(255,round(a[i]-r*D[i])))
# what is left (a rounding of the 8 bits): under the letters, the mean of the pixels around that are not letters, mixed in
mask=bytearray(W*H)
for y in range(Y0,Y1):
    for x in range(X0,X1):
        if max(abs(D[px(y,x,c)]) for c in range(3))>2:
            for dy in (-1,0,1):
                for dx in (-1,0,1): mask[(y+dy)*W+x+dx]=1
src=bytes(o)
for y in range(Y0,Y1):
    for x in range(X0,X1):
        if not mask[y*W+x]: continue
        s=[0,0,0]; n=0
        for dy in range(-14,15):
            for dx in range(-9,10):
                k=(y+dy)*W+x+dx
                if y+dy<H and not mask[k]:
                    w=1/(1+dx*dx+dy*dy*1.5); n+=w
                    for c in range(3): s[c]+=w*src[k*3+c]
        for c in range(3): o[px(y,x,c)]=round(s[c]/n) if n else src[px(y,x,c)]
subprocess.run(['ffmpeg','-v','error','-y','-f','rawvideo','-pix_fmt','rgb24','-s','960x544','-i','-',S+'titre-sans.png'],input=bytes(o),check=True)
