# run.py : a small R5900 interpreter over a RAM snapshot. call(f, a0, a1..) -> v0, with a trace of the calls and branches
import struct, math, sys
class M:
    def __init__(s, path, gp=None):
        s.r=bytearray(open(path,'rb').read()[:0x2000000]); s.g=[0]*32; s.f=[0.0]*32; s.hi=s.lo=0; s.acc=0.0; s.cc=False; s.trace=[]; s.skip={}; s.depth=0; s.log=True; s.n=0
    def rd(s,a,n,sg=False): return int.from_bytes(s.r[a&0x1FFFFFF:(a&0x1FFFFFF)+n],'little',signed=sg)
    def wr(s,a,n,v): s.r[a&0x1FFFFFF:(a&0x1FFFFFF)+n]=(v&((1<<8*n)-1)).to_bytes(n,'little')
    def call(s,pc,*args,sp=0x1FF0000):
        s.g[29]=sp; s.g[31]=0xDEAD0000
        for i,a in enumerate(args): s.g[4+i]=a
        s.run(pc); return s.g[2]&0xFFFFFFFF
    def step(s,w,pc):
        """executes a non branch instruction"""
        g=s.g; op=w>>26; rs=(w>>21)&31; rt=(w>>16)&31; rd=(w>>11)&31; sa=(w>>6)&31; im=w&0xFFFF; si=im-((im&0x8000)<<1); fn=w&63
        X=lambda v: ((v&0xFFFFFFFF)^0x80000000)-0x80000000
        A=(g[rs]+si)&0xFFFFFFFF
        def W(i,v):
            if i: v&=(1<<64)-1; g[i]=v-((v>>63)<<64)
        U=(1<<64)-1
        if op==0:
            a,b=g[rs],g[rt]
            if fn==0: W(rd,X(b<<sa))
            elif fn==2: W(rd,X((b&0xFFFFFFFF)>>sa))
            elif fn==3: W(rd,X(b)>>sa)
            elif fn==4: W(rd,X(b<<(a&31)))
            elif fn==6: W(rd,X((b&0xFFFFFFFF)>>(a&31)))
            elif fn==7: W(rd,X(b)>>(a&31))
            elif fn==10: 
                if b==0: W(rd,a)
            elif fn==11:
                if b!=0: W(rd,a)
            elif fn==0x10: W(rd,s.hi)
            elif fn==0x12: W(rd,s.lo)
            elif fn in(0x18,0x19):
                p=X(a)*X(b) if fn==0x18 else (a&0xFFFFFFFF)*(b&0xFFFFFFFF); s.lo=X(p); s.hi=X(p>>32); W(rd,s.lo)
            elif fn in(0x1A,0x1B):
                x,y=(X(a),X(b)) if fn==0x1A else (a&0xFFFFFFFF,b&0xFFFFFFFF)
                if y: q=int(math.trunc(x/y)) if fn==0x1A else x//y; s.lo=X(q); s.hi=X(x-q*y)
            elif fn in(0x20,0x21): W(rd,X(a+b))
            elif fn in(0x22,0x23): W(rd,X(a-b))
            elif fn==0x24: W(rd,a&b)
            elif fn==0x25: W(rd,a|b)
            elif fn==0x26: W(rd,a^b)
            elif fn==0x27: W(rd,~(a|b))
            elif fn==0x2A: W(rd,int(a<b))
            elif fn==0x2B: W(rd,int((a&U)<(b&U)))
            elif fn in(0x2C,0x2D): W(rd,a+b)
            elif fn in(0x2E,0x2F): W(rd,a-b)
            elif fn==0x38: W(rd,b<<sa)
            elif fn==0x3A: W(rd,(b&U)>>sa)
            elif fn==0x3B: W(rd,b>>sa)
            elif fn==0x3C: W(rd,b<<(sa+32))
            elif fn==0x3E: W(rd,(b&U)>>(sa+32))
            elif fn==0x3F: W(rd,b>>(sa+32))
            elif fn in(0x0F,0x0D): pass
            else: raise Exception('special %X at %X'%(fn,pc))
        elif op in(8,9): W(rt,X(g[rs]+si))
        elif op in(24,25): W(rt,g[rs]+si)
        elif op==10: W(rt,int(g[rs]<si))
        elif op==11: W(rt,int((g[rs]&U)<(si&U)))
        elif op==12: W(rt,g[rs]&im)
        elif op==13: W(rt,g[rs]|im)
        elif op==14: W(rt,g[rs]^im)
        elif op==15: W(rt,X(im<<16))
        elif op==32: W(rt,s.rd(A,1,True))
        elif op==33: W(rt,s.rd(A,2,True))
        elif op==35: W(rt,s.rd(A,4,True))
        elif op==36: W(rt,s.rd(A,1))
        elif op==37: W(rt,s.rd(A,2))
        elif op==55: W(rt,s.rd(A,8,True))
        elif op==34: k=A&3; v=s.rd(A&~3,4); W(rt,X((g[rt]&((1<<(24-8*k))-1))|(v<<(24-8*k))))
        elif op==38: k=A&3; v=s.rd(A&~3,4); m=0xFFFFFFFF>>(8*k); W(rt,X((g[rt]&0xFFFFFFFF&~m)|(v>>(8*k))))
        elif op==42: k=A&3; v=s.rd(A&~3,4); n=8*(k+1); s.wr(A&~3,4,(v>>n<<n)|((g[rt]&0xFFFFFFFF)>>(32-n)))
        elif op==46: k=A&3; v=s.rd(A&~3,4); s.wr(A&~3,4,(v&((1<<8*k)-1))|(g[rt]<<(8*k)))
        elif op==40: s.wr(A,1,g[rt])
        elif op==41: s.wr(A,2,g[rt])
        elif op==43: s.wr(A,4,g[rt])
        elif op==63: s.wr(A,8,g[rt])
        elif op==0x1E: g[rt]=s.rd(A&~15,8,True) if rt else 0
        elif op==0x1F: s.wr(A&~15,8,g[rt]); s.wr((A&~15)+8,8,0)
        elif op==49: s.f[rt]=struct.unpack('<f',s.r[A&0x1FFFFFF:(A&0x1FFFFFF)+4])[0]
        elif op==57: s.r[A&0x1FFFFFF:(A&0x1FFFFFF)+4]=struct.pack('<f',s.f[rt])
        elif op==17:
            F=s.f; q=lambda v: struct.unpack('<f',struct.pack('<f',max(-3.4e38,min(3.4e38,v))))[0]
            if rs==0: W(rt,struct.unpack('<i',struct.pack('<f',F[rd]))[0])
            elif rs==4: F[rd]=struct.unpack('<f',struct.pack('<I',g[rt]&0xFFFFFFFF))[0]
            elif rs in(2,6): pass
            elif rs==20: F[sa]=float(struct.unpack('<i',struct.pack('<f',F[rd]))[0])
            elif rs==16:
                a,b=F[rd],F[rt]
                if fn==0: F[sa]=q(a+b)
                elif fn==1: F[sa]=q(a-b)
                elif fn==2: F[sa]=q(a*b)
                elif fn==3: F[sa]=q(a/b) if b else 3.4e38
                elif fn==4: F[sa]=q(math.sqrt(abs(b)))
                elif fn==5: F[sa]=abs(a)
                elif fn==6: F[sa]=a
                elif fn==7: F[sa]=-a
                elif fn==0x18: s.acc=q(a+b)
                elif fn==0x19: s.acc=q(a-b)
                elif fn==0x1A: s.acc=q(a*b)
                elif fn==0x1E: s.acc=q(s.acc+a*b)
                elif fn==0x1F: s.acc=q(s.acc-a*b)
                elif fn==0x1C: F[sa]=q(s.acc+a*b)
                elif fn==0x1D: F[sa]=q(s.acc-a*b)
                elif fn==0x24: F[sa]=struct.unpack('<f',struct.pack('<i',int(a)))[0]
                elif fn==0x28: F[sa]=max(a,b)
                elif fn==0x29: F[sa]=min(a,b)
                elif fn==0x32: s.cc=a==b
                elif fn in(0x34,0x3C): s.cc=a<b
                elif fn in(0x36,0x3E): s.cc=a<=b
                elif fn==0x30: s.cc=False
                else: raise Exception('fpu %X at %X'%(fn,pc))
            else: raise Exception('cop1 %d at %X'%(rs,pc))
        elif op==28 and fn in(0x18,): p=X(g[rs])*X(g[rt]); W(rd,X(p))
        elif op in(47,51): pass
        else: raise Exception('op %d %08X at %X'%(op,w,pc))
    def run(s,pc):
        g=s.g; st=[]
        while pc!=0xDEAD0000:
            s.n+=1
            if s.n>3000000: raise Exception('too long at %X'%pc)
            if pc in s.skip: g[2]=s.skip[pc](s); s.note('  skip %X -> %X'%(pc,g[2])); pc=g[31]&0xFFFFFFFF; s.depth-=1; continue
            w=s.rd(pc,4); op=w>>26; rs=(w>>21)&31; rt=(w>>16)&31; si=(w&0xFFFF)-((w&0x8000)<<1); fn=w&63; T=pc+4+4*si; taken=None; likely=False
            if op==0 and fn in(8,9):
                t=g[rs]&0xFFFFFFFF
                if fn==9: g[(w>>11)&31]=pc+8
                s.step(s.rd(pc+4,4),pc+4)
                if fn==9: s.note('call %08X from %08X (a0 %X a1 %X)'%(t,pc,g[4]&0xFFFFFFFF,g[5]&0xFFFFFFFF)); s.depth+=1
                elif rs==31: s.depth-=1; s.note('ret v0 %X f0 %g'%(g[2]&0xFFFFFFFF,s.f[0]))
                pc=t; continue
            if op in(2,3):
                t=(pc&0xF0000000)|((w&0x3FFFFFF)<<2)
                if op==3: g[31]=pc+8
                s.step(s.rd(pc+4,4),pc+4)
                if op==3: s.note('call %08X from %08X (a0 %X a1 %X)'%(t,pc,g[4]&0xFFFFFFFF,g[5]&0xFFFFFFFF)); s.depth+=1
                pc=t; continue
            if op in(4,20): taken=g[rs]==g[rt]
            elif op in(5,21): taken=g[rs]!=g[rt]
            elif op in(6,22): taken=g[rs]<=0
            elif op in(7,23): taken=g[rs]>0
            elif op==1 and rt in(0,1,2,3): taken=(g[rs]<0)==(rt in(0,2))
            elif op==17 and rs==8: taken=s.cc==bool(rt&1)
            if taken is not None:
                likely=op>=20 or (op==1 and rt in(2,3)) or (op==17 and rs==8 and rt&2)
                if s.depth==0: s.note('%08X %s'%(pc,'taken -> %X'%T if taken else 'not taken'))
                if taken or not likely: s.step(s.rd(pc+4,4),pc+4)
                pc=T if taken else pc+8; continue
            s.step(w,pc); pc+=4
    def note(s,t):
        if s.log and s.depth<=s.maxdepth: s.trace.append('  '*s.depth+t)
    maxdepth=0
