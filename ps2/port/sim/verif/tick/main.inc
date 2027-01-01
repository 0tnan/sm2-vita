static uint32 rnd(){ static uint64 x=88172645463325252ull; x^=x<<13; x^=x>>7; x^=x<<17; return (uint32)(x>>16); }
int main()
{
	long bad=0, steps=0, slow=0, ints=0;
	for(int round=0; round<20000; round++)
	{
		CGSHandler gs; CGSHandler* pg=&gs; CINTC a,b; Old::CTimer o(a,pg); New::CTimer n(b,pg);
		Old::Iop::CIntc ia; New::Iop::CIntc ib; Old::Iop::CRootCounters co(36864000,ia); New::Iop::CRootCounters cn(36864000,ib);
		int size = (rnd()%4==0)?1+rnd()%40000:1+rnd()%5000;
		for(int k=0;k<400;k++)
		{
			steps++;
			uint32 t = rnd()%3? size : 1+rnd()%size;
			o.Count(t*8); n.Count(t*8); co.Update(t); cn.Update(t);
			if(a.seen!=b.seen||a.n!=b.n||ia.seen!=ib.seen) { if(bad++<5) printf("round %d step %d: interrupts %x %x / %x %x\n",round,k,a.seen,b.seen,ia.seen,ib.seen); }
			ints+=__builtin_popcount(a.seen)+__builtin_popcount(ia.seen); a.seen=b.seen=0; ia.seen=ib.seen=0;
			if(rnd()%16==0)
			{
				uint32 i=rnd()%4, r=rnd()%3, v; uint32 A=0x10000000+i*0x800+r*0x10;
				if(r==0) v=rnd(); else if(r==1) v=(rnd()&0xFFF)|(rnd()%4?0x80:0); else v=rnd()%4?rnd():rnd()%300;
				o.SetRegister(A,v); n.SetRegister(A,v);
				uint32 c=rnd()%6, q=(rnd()%3)*4; uint32 C=(c<3?0x1F801100+c*16:0x1F801480+(c-3)*16)+q;
				v=q==4?(rnd()&0x7FFF):rnd()%3?rnd()&0xFFFF:rnd(); if(q==8&&rnd()%4==0) v=rnd()%600; if(q==8&&rnd()%4==0) v=0; if(q==4&&rnd()%3==0) v|=0x58;
				if(q==4&&c==2) v&=~0x400u; // the only scale it knows is 8
				co.WriteRegister(C,v); cn.WriteRegister(C,v);
			}
			if(rnd()%200==0) gs.f = rnd()%2?15625:15734;
			if(rnd()%100==0) { o.NotifyVBlankStart(); n.NotifyVBlankStart(); }
			if(rnd()%8==0||k==399) for(int i=0;i<4;i++) for(int r=0;r<3;r++) if(o.GetRegister(0x10000000+i*0x800+r*16)!=n.GetRegister(0x10000000+i*0x800+r*16)) { if(bad++<9) printf("round %d step %d: timer %d.%d %x %x\n",round,k,i,r,o.GetRegister(0x10000000+i*0x800+r*16),n.GetRegister(0x10000000+i*0x800+r*16)); }
			if(rnd()%8==0||k==399) for(int c=0;c<6;c++) for(int q=0;q<12;q+=4) { uint32 C=(c<3?0x1F801100+c*16:0x1F801480+(c-3)*16)+q; if(co.ReadRegister(C)!=cn.ReadRegister(C)) { if(bad++<9) printf("round %d step %d: counter %d.%d %x %x\n",round,k,c,q,co.ReadRegister(C),cn.ReadRegister(C)); } }
		}
	}
	printf("%ld steps, %ld interrupts, %ld differences\n",steps,ints,bad); return bad!=0;
}
