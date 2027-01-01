# vif100.py <state.zip> [part] : the display lists that are in a state's memory, cut in parts as Ee_SubSystem.cpp does; and what the largest part (or that one) is made of
import sys,zipfile,struct,collections
def ram(p): return zipfile.ZipFile(p).read('ram')[:0x2000000]
SZ={0:4,1:2,2:1,4:8,5:4,6:2,8:12,9:6,10:3,12:16,13:8,14:4,15:2}
def walk(R,tag):
    B=[]; back=[]; seen=0
    while len(B)<8000:
        if tag&0xF or not 0x1000<=tag<0x2000000-16: return B,False
        w0,w1,t0,t1=struct.unpack_from('<4I',R,tag); q=w0&0xFFFF; i=w0>>28&7; a=w1&0x0FFFFFF0; n=tag+16+q*16
        if w0&0x03FF0000 or q>4000: return B,False
        away=i in(0,3,4); B.append((a if away else tag+16,q,away,(t0,t1),tag))
        if i==1: tag=n
        elif i==2: tag=a
        elif i in(3,4): tag+=16
        elif i==5:
            if len(back)==2: return B,False
            back.append(n); tag=a
        elif i==6:
            if not back: return B,False
            tag=back.pop()
        else: return B,True
    return B,False
def codes(R,B):
    # every VIF code of the list: (block, address, code). A tag's upper half is sent too (TTE)
    left=0; out=[]
    for k,(a,q,away,t,tag) in enumerate(B):
        ws=[(tag+8,t[0]),(tag+12,t[1])]; data=struct.unpack_from('<%dI'%(q*4),R,a) if a+q*16<=len(R) else ()
        seq=list(ws)+[(a+4*i,w) for i,w in enumerate(data)]; i=0
        while i<len(seq):
            if left: s=min(left,len(seq)-i); left-=s; i+=s; continue
            ad,c=seq[i]; i+=1; cmd=c>>24&0x7F; num=c>>16&0xFF or 256
            if cmd>=0x60:
                f=cmd&15; 
                if f not in SZ: return out,'bad code %08X at %08X'%(c,ad)
                left=(num*SZ[f]+3)//4
            elif cmd==0x20: left=1
            elif cmd in(0x30,0x31): left=4
            elif cmd==0x4A: left=num*2
            elif cmd in(0x50,0x51): left=((c&0xFFFF) or 65536)*4
            elif cmd not in(0,1,2,3,4,5,6,7,0x10,0x11,0x13,0x14,0x15,0x17): return out,'bad code %08X at %08X'%(c,ad)
            out.append((k,ad,c))
    return out,None
NAME={0:'NOP',1:'STCYCL',2:'OFFSET',3:'BASE',4:'ITOP',5:'STMOD',6:'MSKPATH3',7:'MARK',0x10:'FLUSHE',0x11:'FLUSH',0x13:'FLUSHA',0x14:'MSCAL',0x15:'MSCALF',0x17:'MSCNT',0x20:'STMASK',0x30:'STROW',0x31:'STCOL',0x4A:'MPG',0x50:'DIRECT',0x51:'DIRECTHL'}
def parts(C):
    P=[[]]; 
    for x in C:
        cmd=x[2]>>24&0x7F
        if (cmd==0x4A and x[2]&0xFFFF==0) or (cmd==0x14 and x[2]&0xFFFF==0): P.append([])
        P[-1].append(x)
    return P
def lists(R):
    S=set(); L=[]
    zones=[(0x1000000,0x1FFFFF0)]
    for a in range(zones[0][0],zones[0][1],16):
        if a in S: continue
        w0=struct.unpack_from('<I',R,a)[0]
        if w0>>28&7 not in(1,2,3,5) or w0&0x03FF0000 or w0==0: continue
        B,ok=walk(R,a)
        if len(B)>150: 
            for b in B: S.add(b[4])
            C,bad=codes(R,B)
            if not bad and ok: L.append((a,B,C,ok,bad))
    return L
if __name__=='__main__':
    R=ram(sys.argv[1])
    for a,B,C,ok,bad in lists(R):
        P=parts(C); n=[sum((c>>24&0x7F) in(0x14,0x15,0x17) for _,_,c in p) for p in P]; i=int(sys.argv[2]) if len(sys.argv)>2 else max(range(len(P)),key=lambda i:n[i])
        print('list at %08X: %d blocks, %s%s; %d parts, %d runs; largest: part %d, %d runs, %d blocks'%(a,len(B),'whole' if ok else 'cut short',', '+bad if bad else '',len(P),sum(n),i,n[i],P[i][-1][0]-P[i][0][0]+1))
