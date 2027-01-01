/* run the automatic and the hand version on the same captures, compare words */
#include <stdint.h>
#include "vu_rt.h"
#include <stdio.h>
#include <string.h>
typedef struct { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; } cap_regs;
typedef struct { uint32_t addr, nkick, cycles, pad; uint32_t kicks[60]; cap_regs in, out; uint8_t micro[16384], memIn[16384], memOut[16384]; } cap_t;
void vu_prog_auto(vu_state*, uint32_t*, uint32_t);
void vu_prog_hand(vu_state*, uint32_t*, uint32_t);
static void setup(vu_state* s, uint32_t* mem, cap_t* c)
{
	memset(s, 0, sizeof(*s));
	memcpy(s->vf, c->in.vf, sizeof(c->in.vf));
	memcpy(&s->acc, c->in.acc, 16);
	for(int k = 0; k < 16; k++) s->vi[k] = (int16_t)c->in.vi[k];
	memcpy(&s->q, &c->in.q, 4); memcpy(&s->i, &c->in.i, 4); memcpy(&s->p, &c->in.p, 4);
	memcpy(mem, c->memIn, 16384);
}
int main(int argc, char** argv)
{
	uint64_t fpcr;
	__asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
	fpcr |= 1u << 24;
	__asm__ volatile("msr fpcr, %0" ::"r"(fpcr));
	FILE* f = fopen(argv[1], "rb");
	static cap_t c;
	static uint32_t a[4096], h[4096];
	int n = 0, shown = 0;
	while(fread(&c, sizeof(c), 1, f) == 1)
	{
		n++;
		vu_state sa, sh;
		setup(&sa, a, &c); setup(&sh, h, &c);
		vu_prog_auto(&sa, a, c.addr); vu_prog_hand(&sh, h, c.addr);
		const uint32_t* want = (const uint32_t*)c.memOut;
		for(int w = 0; w < 4096; w++)
			if(a[w] != h[w] && shown++ < 30)
				printf("run %d qword %d.%d auto %08x (%g) hand %08x (%g) play %08x (%g)\n", n, w / 4, w % 4, a[w], *(float*)&a[w], h[w], *(float*)&h[w], want[w], *(float*)&want[w]);
		for(int r = 1; r < 16; r++)
			if((sa.vi[r] & 0xFFFF) != (sh.vi[r] & 0xFFFF)) printf("run %d vi%d differs\n", n, r);
		if(sa.nkick != sh.nkick || memcmp(sa.kicks, sh.kicks, sizeof(sa.kicks))) printf("run %d kicks differ\n", n);
		if(sa.clip != sh.clip) printf("run %d clip differs\n", n);
		for(int r = 1; r < 32; r++)
			if(0) {}
	}
	printf("%d runs, %d differing words\n", n, shown);
}
