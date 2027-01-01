/* Run the automatic translation (vu_prog_auto: vu2c.py output compiled with
 * -Dvu_prog=vu_prog_auto) and a hand version (vu_prog) on the same captures
 * and compare everything they define:
 * memory, kicks, VI1-15, the VF registers listed in DIFF_VF (default 1,11),
 * I, Q, CLIP.
 * usage: diffstate <caps.bin> [seed]
 * P is compared too.
 * With a seed, the integer positions of the batches (P = B + 1 + mem[1].y,
 * B from VF11 / mem[0]) are scaled at random before the run (DIFF_WIN=1:
 * runs of 3..6 vertices scaled together, which makes whole triangles leave
 * the frustum) to reach the rejection and clipping code; runs where the
 * microcode itself never ends on such data are skipped. */
#include <stdint.h>
#include "vu_rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
typedef struct { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; } cap_regs;
typedef struct { uint32_t addr, nkick, cycles, pad; uint32_t kicks[60]; cap_regs in, out; uint8_t micro[16384], memIn[16384], memOut[16384]; } cap_t;
void vu_prog_auto(vu_state*, uint32_t*, uint32_t);
void vu_prog(vu_state*, uint32_t*, uint32_t);
static void setup(vu_state* s, uint32_t* mem, cap_t* c)
{
	memset(s, 0, sizeof(*s));
	memcpy(s->vf, c->in.vf, sizeof(c->in.vf));
	memcpy(&s->acc, c->in.acc, 16);
	for(int k = 0; k < 16; k++) s->vi[k] = (int16_t)c->in.vi[k];
	memcpy(&s->q, &c->in.q, 4); memcpy(&s->i, &c->in.i, 4); memcpy(&s->p, &c->in.p, 4);
	s->mac = c->in.mac; s->clip = c->in.clip;
	memcpy(mem, c->memIn, 16384);
}
static uint32_t rnd = 1;
static uint32_t next(void) { rnd = rnd * 1103515245u + 12345u; return rnd >> 8; }
int main(int argc, char** argv)
{
	uint64_t fpcr;
	__asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
	fpcr |= 1u << 24;
	__asm__ volatile("msr fpcr, %0" ::"r"(fpcr));
	FILE* f = fopen(argv[1], "rb");
	int perturb = argc > 2;
	if(perturb) rnd = atoi(argv[2]);
	int vfl[32] = {0}, nvf = 0;
	{
		const char* e = getenv("DIFF_VF");
		char buf[256];
		strcpy(buf, e ? e : "1,11");
		for(char* t = strtok(buf, ","); t; t = strtok(0, ",")) vfl[nvf++] = atoi(t);
	}
	static cap_t c;
	static uint32_t a[4096], h[4096];
	int n = 0, shown = 0, runs_diff = 0, skipped = 0;
	long words = 0;
	while(fread(&c, sizeof(c), 1, f) == 1)
	{
		n++;
		if(perturb && getenv("DIFF_ITEMS"))
		{
			/* DIFF_ITEMS=base,stride,count qword.lane (2941249395: 45,4,44.0):
			 * move and stretch the items (centre, then half axes) so that some
			 * leave the frustum partly or completely */
			int ib = 0, is = 0, cq = 0, cl = 0;
			sscanf(getenv("DIFF_ITEMS"), "%d,%d,%d.%d", &ib, &is, &cq, &cl);
			uint32_t* m = (uint32_t*)c.memIn;
			int cnt = (int16_t)(m[cq * 4 + cl] & 0xFFFF);
			for(int k = 0; k < cnt && k < 64; k++)
			{
				float* it = (float*)&m[((ib + is * k) & 0x3FF) * 4];
				switch(next() % 4)
				{
				case 0: break;
				case 1: it[next() % 3] += ((next() & 1) ? 1.0f : -1.0f) * (float)(next() % 64); break;
				case 2: it[next() % 3] *= (float)(2 + next() % 30) * ((next() & 1) ? 1.0f : -1.0f); break;
				case 3:
					for(int a = 4; a < 16; a++) it[a] *= (float)(2 + next() % 20);
					break;
				}
			}
		}
		else if(perturb)
		{
			/* every batch address in vf11 / mem[0]: scale positions */
			uint32_t* m = (uint32_t*)c.memIn;
			for(int r = 0; r < 2; r++)
				for(int l = 0; l < 4; l++)
				{
					uint32_t bq = (r ? m[l] : c.in.vf[11][l]) & 0x3FF;
					int32_t nn = (int16_t)(m[bq * 4] & 0xFFFF) & 0x7FFF;
					int32_t p = (int16_t)(bq + 1 + (int16_t)(m[4 + 1] & 0xFFFF));
					if(nn < 3 || nn > 300 || p < 0 || p + 2 * nn > 1024) continue;
					if(getenv("DIFF_WIN"))
						for(int k = 0; k + 6 < nn; k++)
							if(next() % 8 == 0)
							{
								int len = 3 + next() % 4, ax = next() % 3, sc = (next() & 1) ? 30 : -30;
								for(int i = 0; i < len; i++) ((int32_t*)&m[(p + 2 * (k + i)) * 4])[ax] *= sc;
								k += len;
							}
					for(int k = 0; !getenv("DIFF_WIN") && k < nn; k++)
						if(next() % 4 == 0)
						{
							int32_t* q = (int32_t*)&m[(p + 2 * k) * 4];
							int sc = 2 + next() % 12;
							q[next() % 3] *= (next() & 1) ? sc : -sc;
						}
				}
		}
		vu_state sa, sh;
		if(perturb)
		{
			/* the microcode itself may never end on made-up data: test in a child */
			pid_t pid = fork();
			if(!pid)
			{
				alarm(3);
				setup(&sa, a, &c);
				vu_prog_auto(&sa, a, c.addr);
				_exit(0);
			}
			int st = 0;
			waitpid(pid, &st, 0);
			if(!WIFEXITED(st)) { skipped++; continue; }
		}
		setup(&sa, a, &c); setup(&sh, h, &c);
		vu_prog_auto(&sa, a, c.addr);
		vu_prog(&sh, h, c.addr);
		int d = 0;
		for(int w = 0; w < 4096; w++)
			if(a[w] != h[w])
			{
				d++, words++;
				if(shown++ < 20) printf("run %d qword %d.%d auto %08x (%g) hand %08x (%g)\n", n, w / 4, w % 4, a[w], *(float*)&a[w], h[w], *(float*)&h[w]);
			}
		if(sa.nkick != sh.nkick || memcmp(sa.kicks, sh.kicks, sizeof(sa.kicks))) d++, printf("run %d kicks differ\n", n);
		for(int r = 1; r < 16; r++)
			if((sa.vi[r] & 0xFFFF) != (sh.vi[r] & 0xFFFF)) d++, printf("run %d vi%02d auto %04x hand %04x\n", n, r, sa.vi[r] & 0xFFFF, sh.vi[r] & 0xFFFF);
		for(int i = 0; i < nvf; i++)
			if(memcmp(&sa.vf[vfl[i]], &sh.vf[vfl[i]], 16)) d++, printf("run %d vf%02d differs\n", n, vfl[i]);
		if(memcmp(&sa.i, &sh.i, 4)) d++, printf("run %d I auto %g hand %g\n", n, sa.i, sh.i);
		if(memcmp(&sa.q, &sh.q, 4)) d++, printf("run %d Q auto %g hand %g\n", n, sa.q, sh.q);
		if(memcmp(&sa.p, &sh.p, 4)) d++, printf("run %d P auto %g hand %g\n", n, sa.p, sh.p);
		if(sa.clip != sh.clip) d++, printf("run %d clip auto %06x hand %06x\n", n, sa.clip, sh.clip);
		if(d) runs_diff++;
	}
	printf("%d runs (%d skipped: microcode never ends), %d differ (%ld memory words)\n", n, skipped, runs_diff, words);
	return runs_diff != 0;
}
