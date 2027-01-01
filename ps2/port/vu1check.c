/* Mac check of vu1/: over the runs captured in Play!, a hand version must
 * send the same packets (content at the time of each XGKICK), leave the same
 * memory and end at the same address as the automatic translation.
 *   vu1check <caps.bin>        (vu_auto and vu_hand linked in) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vu_rt.h"

typedef struct { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; } cap_regs;
typedef struct
{
	uint32_t addr, nkick, cycles, pad;
	uint32_t kicks[60];
	cap_regs in, out;
	uint8_t micro[16384], memIn[16384], memOut[16384];
} cap_t;
void vu_auto(vu_state*, uint32_t*, uint32_t);
void vu_hand(vu_state*, uint32_t*, uint32_t);

static struct { uint32_t addr, size; uint32_t data[4096]; } g_log[2][256];
static int g_n[2], g_side;

/* the packet as the GIF reads it: tags until EOP */
void vu_kick(vu_state* s, uint32_t* mem, uint32_t a)
{
	(void)s;
	a &= 0x3FF;
	int k = g_n[g_side]++;
	if(k >= 256) return;
	uint32_t n = 0, *d = g_log[g_side][k].data;
	g_log[g_side][k].addr = a;
	for(int tags = 0; tags < 64; tags++)
	{
		const uint32_t* t = mem + ((a & 0x3FF) << 2);
		uint32_t nloop = t[0] & 0x7FFF, eop = t[0] >> 15 & 1, flg = t[1] >> 26 & 3, nreg = t[1] >> 28;
		if(!nreg) nreg = 16;
		uint32_t q = flg == 0 ? nloop * nreg : flg == 1 ? (nloop * nreg + 1) / 2 : nloop;
		for(uint32_t i = 0; i <= q && n + 4 <= 4096; i++, a++, n += 4) memcpy(d + n, mem + ((a & 0x3FF) << 2), 16);
		if(eop) break;
	}
	g_log[g_side][k].size = n;
}

int main(int argc, char** argv)
{
	uint64_t f;
	__asm__ volatile("mrs %0, fpcr" : "=r"(f));
	__asm__ volatile("msr fpcr, %0" ::"r"(f | (3ull << 22) | (1ull << 24)));
	FILE* in = fopen(argv[1], "rb");
	static cap_t c;
	static uint32_t mem[2][4096] __attribute__((aligned(16)));
	int n = 0, ok = 0, exact = 0;
	uint32_t ends[16], nends = 0;
	while(in && fread(&c, sizeof(c), 1, in) == 1)
	{
		vu_state s[2];
		n++;
		for(g_side = 0; g_side < 2; g_side++)
		{
			vu_state* p = &s[g_side];
			memset(p, 0, sizeof(*p));
			memcpy(p->vf, c.in.vf, sizeof(c.in.vf));
			memcpy(&p->acc, c.in.acc, 16);
			for(int k = 0; k < 16; k++) p->vi[k] = (int16_t)c.in.vi[k];
			memcpy(&p->q, &c.in.q, 4), memcpy(&p->i, &c.in.i, 4), memcpy(&p->p, &c.in.p, 4);
			p->mac = c.in.mac, p->clip = c.in.clip, p->top = c.in.top, p->itop = c.in.itop;
			p->pad[0] = 0xDEAD;
			memcpy(mem[g_side], c.memIn, 16384);
			g_n[g_side] = 0;
			(g_side ? vu_hand : vu_auto)(p, mem[g_side], c.addr);
		}
		int play = !memcmp(mem[1], c.memOut, 16384);
		int pk = g_n[0] == g_n[1], bad = -1;
		for(int k = 0; pk && k < g_n[0] && k < 256; k++)
			if(g_log[0][k].addr != g_log[1][k].addr || g_log[0][k].size != g_log[1][k].size || memcmp(g_log[0][k].data, g_log[1][k].data, g_log[0][k].size * 4)) pk = 0, bad = k;
		int same = !memcmp(mem[0], mem[1], 16384), end = s[0].pad[0] == s[1].pad[0];
		uint32_t e;
		for(e = 0; e < nends && ends[e] != s[0].pad[0]; e++) {}
		if(e == nends && nends < 16) ends[nends++] = s[0].pad[0];
		if(pk && end) ok++;
		if(pk && end && play) exact++;
		if(!pk || !end)
			printf("  run %d entry %04x: packets %d/%d %s (first bad %d), memory %s, end %04x want %04x\n", n, c.addr, g_n[1], g_n[0], pk ? "ok" : "DIFF", bad,
			       same ? "same" : "DIFF", s[1].pad[0], s[0].pad[0]);
		if(bad >= 0 && getenv("VU_SHOW"))
			for(uint32_t w = 0; w < g_log[0][bad].size; w++)
				if(g_log[0][bad].data[w] != g_log[1][bad].data[w])
					printf("    word %u.%u: hand %08x (%g) auto %08x (%g)\n", w / 4, w % 4, g_log[1][bad].data[w], *(float*)&g_log[1][bad].data[w], g_log[0][bad].data[w],
					       *(float*)&g_log[0][bad].data[w]);
	}
	printf("%s: %d/%d runs send the right packets and end right, %d with Play!'s memory; ends", argv[1], ok, n, exact);
	for(uint32_t e = 0; e < nends; e++) printf(" %04x", ends[e]);
	printf("\n");
	return ok != n;
}
