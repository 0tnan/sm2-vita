/* Run a translated VU1 program on captured Play! states and compare.
 * usage: check <vu1cap.bin> [verbose] */
#include <stdint.h>
#include <stdlib.h>
uint16_t g_writer[1024];
uint32_t g_trace[1 << 16], g_ntrace;
uint64_t g_pccount[2048];
#define VU_NOTE_ST(pc, a) (g_writer[(a) & 0x3FF] = (pc))
#include "vu_rt.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; } cap_regs;
typedef struct
{
	uint32_t addr, nkick, cycles, pad;
	uint32_t kicks[60];
	cap_regs in, out;
	uint8_t micro[16384], memIn[16384], memOut[16384];
} cap_t;

static int close_word(uint32_t a, uint32_t b)
{
	if(a == b) return 2;
	int32_t d = (int32_t)(a - b);
	if(d >= -2 && d <= 2) return 1; /* fixed point (FTOI) off by rounding */
	/* small integers look like denormal floats, which the flush-to-zero mode
	 * set in main() would compare as equal: only normal floats get the
	 * relative test (same rule as a9run.py) */
	if(!((a >> 23) & 0xFF) || !((b >> 23) & 0xFF)) return 0;
	float fa, fb;
	memcpy(&fa, &a, 4);
	memcpy(&fb, &b, 4);
	if(isfinite(fa) && isfinite(fb) && fabsf(fa - fb) <= 1e-4f * fmaxf(fabsf(fa), fabsf(fb))) return 1;
	return 0;
}

int main(int argc, char** argv)
{
#if defined(__aarch64__)
	uint64_t fpcr;
	__asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
	fpcr |= 1u << 24; /* flush denormals like the VU and ARMv7 NEON */
	/* VU_RTZ=1: round toward zero like the VU and Play! (ARMv7 NEON can only
	 * round to nearest, so this checks the logic, not the Vita's bits) */
	if(getenv("VU_RTZ")) fpcr |= 3u << 22;
	if(getenv("VU_FZ")) fpcr |= 1u << 24; /* denormals are zeros, as for ARMv7 NEON */
	__asm__ volatile("msr fpcr, %0" ::"r"(fpcr));
#endif
	FILE* f = fopen(argv[1], "rb");
	if(!f) return 1;
	int verbose = argc > 2;
	static cap_t c;
	int n = 0, ok = 0;
	long exact = 0, near = 0, bad = 0;
	while(fread(&c, sizeof(c), 1, f) == 1)
	{
		n++;
		vu_state s;
		memset(&s, 0, sizeof(s));
		memcpy(s.vf, c.in.vf, sizeof(c.in.vf));
		memcpy(&s.acc, c.in.acc, 16);
		for(int k = 0; k < 16; k++) s.vi[k] = (int16_t)c.in.vi[k];
		memcpy(&s.q, &c.in.q, 4);
		memcpy(&s.i, &c.in.i, 4);
		memcpy(&s.p, &c.in.p, 4);
		s.mac = c.in.mac;
		s.clip = c.in.clip;
		s.top = c.in.top;
		s.itop = c.in.itop;
		s.pad[1] = c.in.r;
		static uint32_t mem[4096];
		memcpy(mem, c.memIn, sizeof(mem));
		memset(g_writer, 0, sizeof(g_writer));
		g_ntrace = 0;
		vu_prog(&s, mem, c.addr);
		long e = 0, nr = 0, b = 0;
		int first = -1;
		const uint32_t* want = (const uint32_t*)c.memOut;
		for(int w = 0; w < 4096; w++)
		{
			int r = close_word(mem[w], want[w]);
			if(r == 2) e++;
			else if(r == 1) nr++;
			else
			{
				b++;
				if(first < 0) first = w;
			}
		}
		/* Play! records at most 60 kicks (nkick stays 60), vu_state keeps the
		 * last 64: compare the count up to 60 and the kicks both still hold */
		if(getenv("VU_DUMP")) // for armcheck.py: what this run gives
		{
			FILE* d = fopen(getenv("VU_DUMP"), n == 0 ? "wb" : "ab");
			fwrite(mem, 16384, 1, d), fwrite(s.vf, 512, 1, d), fwrite(s.vi, 64, 1, d), fwrite(&s.nkick, 4, 1, d), fwrite(&s.clip, 4, 1, d), fwrite(s.kicks, 256, 1, d);
			fclose(d);
		}
		uint32_t kickmask = getenv("VU_PACKETS") ? ~0u : 0x3FF; // vuauto.py: with a hash of the packets
		int kicks_ok = c.nkick < 60 ? s.nkick == c.nkick : s.nkick >= 60;
		for(uint32_t k = s.nkick > 64 ? s.nkick - 64 : 0; kicks_ok && k < c.nkick && k < 60; k++)
			kicks_ok = ((s.kicks[k & 63] ^ c.kicks[k]) & kickmask) == 0;
		int vi_ok = 1;
		for(int k = 1; k < 16; k++)
			if((uint32_t)(s.vi[k] & 0xFFFF) != (c.out.vi[k] & 0xFFFF)) vi_ok = 0;
		if(getenv("VU_KEPT")) /* "vf12.w acc.x ...": the lanes that the next program may read */
		{
			static char kept[8192];
			strncpy(kept, getenv("VU_KEPT"), sizeof(kept) - 1);
			for(char* w = strtok(kept, " "); w; w = strtok(NULL, " "))
			{
				int r = 32, l;
				if(!strncmp(w, "vf", 2)) r = atoi(w + 2);
				else if(strncmp(w, "acc", 3)) continue;
				l = strchr("xyzw", w[strlen(w) - 1]) - "xyzw";
				uint32_t got[4], want = r == 32 ? c.out.acc[l] : c.out.vf[r][l];
				vst1q_u32(got, vreinterpretq_u32_f32(r == 32 ? s.acc : s.vf[r]));
				if(close_word(got[l], want) == 0 && !(isnan(vgetq_lane_f32(vreinterpretq_f32_u32(vdupq_n_u32(want)), 0))))
				{
					if(vi_ok) printf("   run %d: %s got %08x want %08x in %08x\n", n, w, got[l], want, r == 32 ? c.in.acc[l] : c.in.vf[r][l]);
					vi_ok = 0;
				}
			}
		}
		if(getenv("VU_WATCH")) /* "run:word,run:word": word = qword*4+lane */
			for(const char* w = getenv("VU_WATCH"); *w;)
			{
				int r = 0, q = 0, l = 0, nn = 0;
				if(sscanf(w, "%d:%d.%d%n", &r, &q, &l, &nn) < 3) break;
				w += nn + (w[nn] == ',');
				if(r == n)
					printf("  run %d word %d.%d got %08x want %08x in %08x by %04x\n", r, q, l, mem[q * 4 + l], want[q * 4 + l],
					       ((const uint32_t*)c.memIn)[q * 4 + l], g_writer[q]);
			}
		exact += e;
		near += nr;
		bad += b;
		if(!b && kicks_ok && vi_ok) ok++;
		if(verbose || b || !kicks_ok || !vi_ok)
		{
			printf("run %2d: words exact %ld near %ld bad %ld kicks %u/%u %s vi %s", n, e, nr, b, s.nkick, c.nkick,
			       kicks_ok ? "ok" : "DIFF", vi_ok ? "ok" : "DIFF");
			if(first >= 0)
				printf("  first bad qword %d.%d got %08x want %08x (in %08x) written at %04x", first / 4, first % 4, mem[first], want[first],
				       ((const uint32_t*)c.memIn)[first], g_writer[first / 4]);
			if(verbose > 0 && b)
				for(int w = 0; w < 4096; w++)
					if(!close_word(mem[w], want[w]))
						printf("\n    qword %4d.%d got %08x (%g) want %08x (%g) by %04x", w / 4, w % 4, mem[w], *(float*)&mem[w], want[w], *(float*)&want[w], g_writer[w / 4]);
			printf("\n");
		}
	}
	if(getenv("VU_PCCOUNT"))
	{
		FILE* t = fopen(getenv("VU_PCCOUNT"), "wb");
		fwrite(g_pccount, 8, 2048, t);
		fclose(t);
	}
	if(getenv("VU_DUMPTRACE"))
	{
		FILE* t = fopen(getenv("VU_DUMPTRACE"), "wb");
		fwrite(g_trace, 4, g_ntrace, t);
		fclose(t);
	}
	printf("%d/%d runs match; memory words: exact %ld, within rounding %ld, wrong %ld\n", ok, n, exact, near, bad);
	return ok == n ? 0 : 1;
}
