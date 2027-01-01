/* peoplecheck.c <pieces>... : the programs of the people in the streets, as translated and with their loop by hand (loop1b48.h),
 * from every start that SM2_PIECES recorded (maccheck, "pieces:n"). Everything has to be the same: memory, packets, registers.
 *   cc -O2 -ffp-contract=off -fno-strict-aliasing -I. peoplecheck.c -o peoplecheck */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <fenv.h>
#include "../port/vu1/vu_rt.h"
static long s_turns = 0;
#define LOOP1B48_OFF
#define vu_auto_17a0_4f459d70 old_17a0
#define vu_auto_1720_2c72fdef old_1720
#include "../port/vu1/auto/17a0_4f459d70.c"
#define VU_CLAMPF_DEFINED
#define VU_DIV_DEFINED
#include "../port/vu1/auto/1720_2c72fdef.c"
#undef LOOP1B48_OFF
#undef LOOP1B48_HERE
#undef vu_auto_17a0_4f459d70
#undef vu_auto_1720_2c72fdef
#define LOOP1B48_HERE(turns) \
	if((turns) >= 4) \
	{ \
		const loop1b48_constants k_ = {{vu_f(0x3c042108), VU_GET(vf18, 3), VU_GET(vf19, 3), 0}, vf4, vf5, vf6, vf7, vf8, vf9, vf10, vf3, vf2, vf11, vf12, vf13, vf14, vf16, vf15}; \
		loop1b48_carry y_ = {vf17, vf22, vf18, vf21, vf19, q_hold, q, vi10, vi1, clip}; \
		const int done_ = loop1b48(mem, vi7, vi9, vi8, (turns) & ~1, &k_, &y_); \
		if(done_) \
		{ \
			s_turns += done_; \
			vf17 = y_.col3, vf22 = y_.col2, vf18 = y_.col1, vf21 = y_.s, vf19 = y_.uv; \
			q_hold = y_.q, q = y_.q_before, vi10 = y_.w, vi1 = y_.out, clip = y_.clip; \
			vi7 += 3 * done_, vi9 += 2 * done_; \
			goto L_1b48; \
		} \
	}
#include "../port/vu1/auto/17a0_4f459d70.c"
#include "../port/vu1/auto/1720_2c72fdef.c"
typedef struct { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; } REGS;
static void load(vu_state* s, const REGS* r)
{
	memset(s, 0, sizeof(*s));
	memcpy(s->vf, r->vf, sizeof(r->vf)); memcpy(&s->acc, r->acc, 16); memcpy(s->vi, r->vi, 64);
	memcpy(&s->q, &r->q, 4); memcpy(&s->i, &r->i, 4); memcpy(&s->p, &r->p, 4);
	s->clip = r->clip, s->mac = r->mac, s->status = r->status, s->top = r->top, s->itop = r->itop;
}
int main(int n, char** v)
{
	static uint32_t mem[2][4096 + 64] __attribute__((aligned(16))); /* the translated loop reads a little past the end for a bone at 3FD or more */
	static vu_state s[2];
	long runs = 0, badMem = 0, badRegs = 0, badKicks = 0, clips = 0;
	for(int a = 1; a < n; a++)
	{
		FILE* f = fopen(v[a], "rb"); fseek(f, 0, SEEK_END); long size = ftell(f) / 4; rewind(f);
		uint32_t* w = malloc(size * 4); size = fread(w, 4, size, f); fclose(f);
		for(long i = 0; i + 4 < size; i++)
		{
			if(w[i] != 0x52415453) continue; /* STAR: entry, name (64), size of the registers, registers, memory */
			const char* name = (const char*)(w + i + 2);
			const uint32_t entry = w[i + 1], words = w[i + 18];
			if((words != sizeof(REGS) / 4) || (strncmp(name, "auto_17a0", 9) && strncmp(name, "auto_1720", 9))) continue;
			const REGS* r = (const REGS*)(w + i + 19); const uint32_t* m = w + i + 19 + words;
			for(int mode = 0; mode < (getenv("MODES") ? atoi(getenv("MODES")) : 64); mode++)
			{
				fesetround((mode & 1) ? FE_TOWARDZERO : FE_TONEAREST);
#ifdef __aarch64__
				{ uint64_t c; __asm__("mrs %0, fpcr" : "=r"(c)); c |= 3u << 24; __asm__("msr fpcr, %0" : : "r"(c)); } /* like NEON on the console: one NaN, no denormals */
#endif
				load(&s[0], r), memcpy(mem[0], m, 0x4000);
				if(mode >= 2) /* the camera moved: some vertices are out of the volume */
				{
					float* c = (float*)&s[0].vf[7];
					c[0] += (rand() % 2001 - 1000) * 0.001f * fabsf(c[3]), c[1] += (rand() % 2001 - 1000) * 0.001f * fabsf(c[3]), c[2] += (rand() % 5 == 0) * c[3];
					if(rand() % 4 == 0) c[3] *= (rand() % 200) * 0.01f - 0.5f;
				}
				if(mode >= 16) /* any data */
				{
					for(int j = 0; j < 40; j++) mem[0][rand() % 4096] ^= 1u << (rand() % 32);
					for(int j = rand() % 3; j > 0; j--) mem[0][rand() % 4096] = (uint32_t)rand() * 5;
				}
				s[1] = s[0], memcpy(mem[1], mem[0], 0x4000);
				if(!strncmp(name, "auto_17a0", 9)) old_17a0(&s[0], mem[0], entry), vu_auto_17a0_4f459d70(&s[1], mem[1], entry);
				else old_1720(&s[0], mem[0], entry), vu_auto_1720_2c72fdef(&s[1], mem[1], entry);
				runs++; for(int j = 7; j < 1000; j += 1) if((mem[0][j * 4 + 3] & 0xFFFF8008u) == 0xFFFF8008u) clips++;
				if(memcmp(mem[0], mem[1], 0x4000)) { if(badMem++ < 4) for(int j = 0, c = 0; j < 4096 && c < 6; j++) if(mem[0][j] != mem[1][j]) printf("run %ld (%s %x) memory %x.%d: %08X, not %08X\n", runs, name, entry, j / 4, j & 3, mem[1][j], mem[0][j]), c++; }
				if((s[0].nkick != s[1].nkick) || memcmp(s[0].kicks, s[1].kicks, sizeof(s[0].kicks))) badKicks++;
				int bad = 0;
				for(int j = 0; j < 32 * 4; j++) if(((uint32_t*)s[0].vf)[j] != ((uint32_t*)s[1].vf)[j]) { bad = 1; if(badRegs < 6) printf("run %ld vf%d.%d: %08X, not %08X\n", runs, j / 4, j & 3, ((uint32_t*)s[1].vf)[j], ((uint32_t*)s[0].vf)[j]); }
				for(int j = 0; j < 16; j++) if(s[0].vi[j] != s[1].vi[j]) { bad = 1; if(badRegs < 6) printf("run %ld vi%d: %X, not %X\n", runs, j, s[1].vi[j], s[0].vi[j]); }
				if(memcmp(&s[0].acc, &s[1].acc, 16) || memcmp(&s[0].q, &s[1].q, 12) || (s[0].clip != s[1].clip) || (s[0].pad[0] != s[1].pad[0])) { bad = 1; if(badRegs < 6) printf("run %ld acc, q, clip (%06X, not %06X) or end\n", runs, s[1].clip, s[0].clip); }
				badRegs += bad;
			}
		}
		free(w);
	}
	printf("%ld runs, %ld turns by hand (%.1f a run), %ld vertices out | DIFFERENT: memory %ld, packets %ld, registers %ld\n", runs, s_turns, (double)s_turns / (runs ? runs : 1), clips, badMem, badKicks, badRegs);
	return badMem || badKicks || badRegs || !runs;
}
