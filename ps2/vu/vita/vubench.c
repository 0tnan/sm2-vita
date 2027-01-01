/* SM2 VU1 bench: runs the VU1 microprograms of the city, translated to C +
 * NEON (../vu2c.py, automatic) and rewritten by hand (../hand*.c), on the
 * CPU over the runs captured in Play! (../caps-<entry>.bin, 40 per entry),
 * checks the results like ../check.c and times them. Built for the PS Vita
 * (./build.sh) and for the Mac (./build.sh mac) to check the logic first.
 *
 * Vita: captures in ux0:data/sm2vu/, result.txt written there, text on
 * screen, CPU at 444 MHz. Mac: vubench <caps dir> [result.txt].
 *
 * Timing: each run is repeated with its input memory restored (only the
 * quadwords the program changes) and its registers reloaded, minus the same
 * loop without the program. Data and code stay in the caches: warm figures. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "vu_rt.h"

#ifdef __vita__
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <malloc.h>
#include "font.h"
#define DATA_DIR "ux0:data/sm2vu/"
#else
#include <time.h>
#endif

#define PAIRS_LO 1.7e6 /* VU1 instruction pairs per frame in the city (Play! profile) */
#define PAIRS_HI 2.0e6

typedef void (*vu_fn)(vu_state*, uint32_t*, uint32_t);
struct prog
{
	const char* name;
	vu_fn fn;
	const char* caps; /* comma-separated entries */
	double share;     /* hand versions: share of the city's VU1 pairs, % */
	int set;          /* 0 main versions, 1 hand versions built otherwise, 2+ variants of one program */
	const char* base; /* version a variant is compared with */
	/* A9 model (../a9-result.txt) per entry: runs ok, cycles/pair low, high */
	int model_ok[4];
	double model_lo[4], model_hi[4];
};
#define PROG_DECL
#include "progs.h"
#undef PROG_DECL
static const struct prog progs[] = {
#include "progs.h"
};
#define NPROGS (sizeof(progs) / sizeof(progs[0]))

/* ---- captures (../check.c layout, without the microcode) --------------- */
typedef struct { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; } cap_regs;
typedef struct
{
	uint32_t addr, nkick, cycles, pad;
	uint32_t kicks[60];
	cap_regs in, out;
	uint8_t micro[16384], memIn[16384], memOut[16384];
} cap_t;
typedef struct
{
	uint32_t addr, nkick, cycles, pad;
	uint32_t kicks[60];
	cap_regs in, out;
	uint32_t memIn[4096] __attribute__((aligned(16)));
	uint32_t memOut[4096];
} run_t;
struct capfile
{
	char tag[8];
	int n;
	run_t* runs;
};
static struct capfile g_caps[32];
static int g_ncaps;

/* ---- platform --------------------------------------------------------- */
static FILE* g_result;
static int g_mhz;
#ifdef __vita__
#define SCREEN_W 960
#define SCREEN_H 544
#define COLS 80
#define ROWS 22
static uint32_t* g_fb;
static char g_lines[ROWS][COLS + 1];
static uint32_t g_colors[ROWS];
static int g_nlines;
static void draw_line(int row, const char* s, uint32_t color)
{
	uint32_t* base = g_fb + (row * 24 + 8) * SCREEN_W;
	for(int y = 0; y < 24; y++)
		for(int x = 0; x < SCREEN_W; x++) base[y * SCREEN_W + x] = 0xFF201810;
	for(int c = 0; s[c] && c < COLS; c++)
	{
		unsigned ch = (unsigned char)s[c];
		if(ch < 32 || ch > 126) ch = '?';
		const unsigned short* g = font12x24[ch - 32];
		for(int y = 0; y < 24; y++)
			for(int x = 0; x < 12; x++)
				if(g[y] >> (11 - x) & 1) base[y * SCREEN_W + c * 12 + x] = color;
	}
}
static void say(uint32_t color, const char* fmt, ...)
{
	char buf[COLS + 1];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if(g_nlines == ROWS)
	{
		memmove(g_lines[0], g_lines[1], sizeof(g_lines[0]) * (ROWS - 1));
		memmove(&g_colors[0], &g_colors[1], sizeof(g_colors[0]) * (ROWS - 1));
		g_nlines--;
	}
	memcpy(g_lines[g_nlines], buf, sizeof(buf));
	g_colors[g_nlines++] = color;
	for(int r = 0; r < g_nlines; r++) draw_line(r, g_lines[r], g_colors[r]);
}
static uint64_t now_us(void) { return sceKernelGetProcessTimeWide(); }
int _newlib_heap_size_user = 96 * 1024 * 1024;
static void* big_alloc(size_t size) { return memalign(64, size); }
#define WHITE 0xFFFFFFFF
#define GREEN 0xFF60E060
#define RED 0xFF6060FF
#define GREY 0xFFB0B0B0
#define YELLOW 0xFF40E0F0
#else
#define WHITE 0
#define GREEN 0
#define RED 0
#define GREY 0
#define YELLOW 0
static void say(uint32_t color, const char* fmt, ...)
{
	(void)color;
	va_list ap;
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	printf("\n");
	fflush(stdout);
}
static uint64_t now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + t.tv_nsec / 1000;
}
static void* big_alloc(size_t size)
{
	void* p = NULL;
	return posix_memalign(&p, 64, size) ? NULL : p;
}
#endif

/* host FPU like the A9 model and the VU: flush to zero, round to nearest
 * (ARMv7 NEON always works that way; this sets the scalar VFP ops too) */
static void fp_setup(void)
{
#if defined(__arm__)
	__asm__ volatile("vmsr fpscr, %0" ::"r"(1u << 24));
#elif defined(__aarch64__)
	uint64_t f;
	__asm__ volatile("mrs %0, fpcr" : "=r"(f));
	f = (f & ~(3ull << 22)) | (1ull << 24);
	__asm__ volatile("msr fpcr, %0" ::"r"(f));
#endif
}

/* ---- checks (same rules as ../check.c and ../a9run.py) ---------------- */
static int close_word(uint32_t a, uint32_t b)
{
	if(a == b) return 2;
	int32_t d = (int32_t)(a - b);
	if(d >= -2 && d <= 2) return 1;
	if(!((a >> 23) & 0xFF) || !((b >> 23) & 0xFF)) return 0;
	float fa, fb;
	memcpy(&fa, &a, 4);
	memcpy(&fb, &b, 4);
	if(isfinite(fa) && isfinite(fb) && fabsf(fa - fb) <= 1e-4f * fmaxf(fabsf(fa), fabsf(fb))) return 1;
	return 0;
}

static void init_state(vu_state* s, const run_t* c)
{
	memset(s, 0, sizeof(*s));
	memcpy(s->vf, c->in.vf, sizeof(c->in.vf));
	memcpy(&s->acc, c->in.acc, 16);
	for(int k = 0; k < 16; k++) s->vi[k] = (int16_t)c->in.vi[k];
	memcpy(&s->q, &c->in.q, 4);
	memcpy(&s->i, &c->in.i, 4);
	memcpy(&s->p, &c->in.p, 4);
	s->mac = c->in.mac;
	s->clip = c->in.clip;
	s->top = c->in.top;
	s->itop = c->in.itop;
}

/* returns 1 if the run gives Play!'s results; *wrong = memory words off */
static int check_run(const vu_state* s, const uint32_t* mem, const run_t* c, long* wrong)
{
	long b = 0;
	for(int w = 0; w < 4096; w++)
		if(!close_word(mem[w], c->memOut[w])) b++;
	int kicks_ok = c->nkick < 60 ? s->nkick == c->nkick : s->nkick >= 60;
	for(uint32_t k = s->nkick > 64 ? s->nkick - 64 : 0; kicks_ok && k < c->nkick && k < 60; k++)
		kicks_ok = (s->kicks[k & 63] & 0x3FF) == (c->kicks[k] & 0x3FF);
	int vi_ok = 1;
	for(int k = 1; k < 16; k++)
		if((uint32_t)(s->vi[k] & 0xFFFF) != (c->out.vi[k] & 0xFFFF)) vi_ok = 0;
	*wrong = b;
	return !b && kicks_ok && vi_ok;
}

/* ---- loading ---------------------------------------------------------- */
static int load_caps(const char* dir)
{
	static cap_t tmp;
	for(unsigned p = 0; p < NPROGS; p++)
	{
		const char* c = progs[p].caps;
		while(*c)
		{
			char tag[8];
			int n = 0;
			while(c[n] && c[n] != ',' && n < 7) tag[n] = c[n], n++;
			tag[n] = 0;
			c += n + (c[n] == ',');
			int have = 0;
			for(int k = 0; k < g_ncaps; k++) have |= !strcmp(g_caps[k].tag, tag);
			if(have) continue;
			char path[256];
			snprintf(path, sizeof(path), "%scaps-%s.bin", dir, tag);
			FILE* f = fopen(path, "rb");
			if(!f)
			{
				say(RED, "Fichier introuvable : %s", path);
				return 0;
			}
			struct capfile* cf = &g_caps[g_ncaps++];
			snprintf(cf->tag, sizeof(cf->tag), "%s", tag);
			cf->runs = big_alloc(sizeof(run_t) * 48);
			cf->n = 0;
			if(!cf->runs)
			{
				say(RED, "Pas assez de memoire (caps-%s)", tag);
				fclose(f);
				return 0;
			}
			while(cf->n < 48 && fread(&tmp, sizeof(tmp), 1, f) == 1)
			{
				run_t* r = &cf->runs[cf->n++];
				memcpy(r, &tmp, offsetof(cap_t, micro));
				memcpy(r->memIn, tmp.memIn, 16384);
				memcpy(r->memOut, tmp.memOut, 16384);
			}
			fclose(f);
			if(g_result)
			{
				fprintf(g_result, "# loaded caps-%s: %d runs\n", tag, cf->n);
				fflush(g_result);
			}
		}
	}
	say(GREY, "%d fichiers de captures charges", g_ncaps);
	return 1;
}

static struct capfile* find_caps(const char* tag)
{
	for(int k = 0; k < g_ncaps; k++)
		if(!strcmp(g_caps[k].tag, tag)) return &g_caps[k];
	return NULL;
}

/* ---- timing ----------------------------------------------------------- */
static uint32_t g_work[4096] __attribute__((aligned(64)));
static vu_state g_s __attribute__((aligned(16)));

/* quadword runs to copy back from the input after the program ran */
struct qrun
{
	uint16_t first, count;
};
static struct qrun g_restore[2048];
static int g_nrestore;

static uint64_t loop(vu_fn fn, const vu_state* st0, const run_t* c, uint32_t reps, int run)
{
	uint64_t t0 = now_us();
	for(uint32_t k = 0; k < reps; k++)
	{
		memcpy(&g_s, st0, sizeof(g_s));
		__asm__ volatile("" ::"r"(&g_s) : "memory");
		if(run) fn(&g_s, g_work, c->addr);
		for(int r = 0; r < g_nrestore; r++)
			memcpy(g_work + g_restore[r].first * 4, c->memIn + g_restore[r].first * 4, g_restore[r].count * 16);
		__asm__ volatile("" ::"r"(g_work) : "memory");
	}
	return now_us() - t0;
}

/* cycles taken by one run of the program, caches warm */
static double time_run(vu_fn fn, const run_t* c)
{
	static vu_state st0 __attribute__((aligned(16)));
	init_state(&st0, c);
	memcpy(g_work, c->memIn, 16384);
	/* which quadwords change */
	memcpy(&g_s, &st0, sizeof(g_s));
	fn(&g_s, g_work, c->addr);
	g_nrestore = 0;
	for(int q = 0; q < 1024; q++)
	{
		if(!memcmp(g_work + q * 4, c->memIn + q * 4, 16)) continue;
		if(g_nrestore && g_restore[g_nrestore - 1].first + g_restore[g_nrestore - 1].count == q)
			g_restore[g_nrestore - 1].count++;
		else
			g_restore[g_nrestore++] = (struct qrun){(uint16_t)q, 1};
	}
	memcpy(g_work, c->memIn, 16384);
	uint32_t reps = 8;
	uint64_t t;
	while((t = loop(fn, &st0, c, reps, 1)) < 4000 && reps < (1u << 24)) reps *= 2;
	uint64_t a = loop(fn, &st0, c, reps, 1);
	uint64_t b = loop(fn, &st0, c, reps, 0);
	double us = ((double)a - (double)b) / reps;
	return us > 0 ? us * g_mhz : 0;
}

/* ---- bench ------------------------------------------------------------ */
struct total
{
	double cyc, pairs;
};

static int bench(const char* dir, const char* result_path)
{
	g_result = fopen(result_path, "w");
	if(!g_result) say(RED, "Impossible d'ecrire %s", result_path);
	say(GREY, "Chargement des captures...");
	if(!load_caps(dir))
	{
		if(g_result) fclose(g_result);
		return 1;
	}
	if(g_result)
		fprintf(g_result, "# prog entry runs_ok/runs wrong_words pairs cycles/pair  model_ok model_lo model_hi  (CPU %d MHz, warm)\n",
		        g_mhz);
	fp_setup();
	static struct total hand[NPROGS];
	struct total autos = {0, 0};
	int all_like_model = 1;
	for(unsigned p = 0; p < NPROGS; p++)
	{
		const struct prog* pr = &progs[p];
		hand[p] = (struct total){0, 0};
		const char* c = pr->caps;
		for(int e = 0; *c; e++)
		{
			char tag[8];
			int n = 0;
			while(c[n] && c[n] != ',' && n < 7) tag[n] = c[n], n++;
			tag[n] = 0;
			c += n + (c[n] == ',');
			struct capfile* cf = find_caps(tag);
			int ok = 0;
			long wrong = 0;
			double cyc = 0, pairs = 0;
			for(int r = 0; r < cf->n; r++)
			{
				const run_t* run = &cf->runs[r];
				init_state(&g_s, run);
				memcpy(g_work, run->memIn, 16384);
				pr->fn(&g_s, g_work, run->addr);
				long w;
				ok += check_run(&g_s, g_work, run, &w);
				wrong += w;
				double rc = time_run(pr->fn, run);
				cyc += rc;
				pairs += run->cycles / 2;
				if(g_result) fprintf(g_result, "  %s %s run %d pairs %u cycles %.0f\n", pr->name, tag, r + 1, run->cycles / 2, rc);
			}
			double cpp = pairs > 0 ? cyc / pairs : 0;
			int like = ok == pr->model_ok[e];
			all_like_model &= like;
			say(like ? GREEN : RED, "%-9s %-5s %2d/%d (modele %2d) %5.2f cycles/paire (modele %.1f-%.1f)", pr->name, tag, ok, cf->n,
			    pr->model_ok[e], cpp, pr->model_lo[e], pr->model_hi[e]);
			if(g_result)
			{
				fprintf(g_result, "%s %s %d/%d %ld %.0f %.3f  %d %.1f %.1f\n", pr->name, tag, ok, cf->n, wrong, pairs, cpp,
				        pr->model_ok[e], pr->model_lo[e], pr->model_hi[e]);
				fflush(g_result);
			}
			hand[p].cyc += cyc;
			hand[p].pairs += pairs;
			if(pr->set == 0 && pr->share == 0)
			{
				autos.cyc += cyc;
				autos.pairs += pairs;
			}
		}
	}
	/* hand versions weighted by their share of the city's VU1 work, the
	 * rest (15 %) at the cost of the automatic translations */
	double wsum = 0, wcpp = 0;
	for(unsigned p = 0; p < NPROGS; p++)
		if(progs[p].set == 0 && progs[p].share > 0 && hand[p].pairs > 0)
		{
			wsum += progs[p].share;
			wcpp += progs[p].share * hand[p].cyc / hand[p].pairs;
		}
	double hand_cpp = wsum > 0 ? wcpp / wsum : 0;
	double auto_cpp = autos.pairs > 0 ? autos.cyc / autos.pairs : 0;
	double whole = (wsum * hand_cpp + (100 - wsum) * auto_cpp) / 100;
	double frame = g_mhz * 1e6 / 30;
	say(WHITE, "");
	say(all_like_model ? GREEN : RED, all_like_model ? "Resultats identiques au modele A9 (memes executions justes)" : "Resultats DIFFERENTS du modele A9");
	say(YELLOW, "A la main : %.2f cycles/paire (modele 2,1-3,9) ; auto : %.2f", hand_cpp, auto_cpp);
	say(YELLOW, "VU1 entier : %.2f cycles/paire (modele 2,8-5,6)", whole);
	say(YELLOW, "VU1 en ville a 30 images/s : %.0f a %.0f %% d'un coeur a %d MHz", 100 * whole * PAIRS_LO / frame,
	    100 * whole * PAIRS_HI / frame, g_mhz);
	/* set 1: all hand versions built another way, weighted the same way */
	double w1 = 0, c1 = 0;
	for(unsigned p = 0; p < NPROGS; p++)
		if(progs[p].set == 1 && progs[p].share > 0 && hand[p].pairs > 0)
		{
			w1 += progs[p].share;
			c1 += progs[p].share * hand[p].cyc / hand[p].pairs;
		}
	if(w1 > 0)
	{
		say(YELLOW, "A la main, ordonnancement par gcc : %.2f cycles/paire (avant %.2f)", c1 / w1, hand_cpp);
		if(g_result) fprintf(g_result, "# set 1 (gcc scheduling) hand %.3f cycles/pair (main %.3f)\n", c1 / w1, hand_cpp);
	}
	/* variants of one program, against their base version */
	for(unsigned p = 0; p < NPROGS; p++)
		if(progs[p].set >= 2 && hand[p].pairs > 0)
			for(unsigned b = 0; b < NPROGS; b++)
				if(progs[b].set == 0 && !strcmp(progs[b].name, progs[p].base) && hand[b].pairs > 0)
				{
					double v = hand[p].cyc / hand[p].pairs, o = hand[b].cyc / hand[b].pairs;
					say(YELLOW, "%-9s : %.2f cycles/paire, %s : %.2f (x%.2f)", progs[p].name, v, progs[b].name, o, o / v);
					if(g_result) fprintf(g_result, "# variant %s %.3f cycles/pair, %s %.3f\n", progs[p].name, v, progs[b].name, o);
				}
	if(g_result)
	{
		fprintf(g_result, "# hand %.3f cycles/pair (weighted, %.1f %% of VU1), auto %.3f, whole VU1 %.3f, core share at 30 fps %.3f-%.3f, CPU %d MHz, like model %d\n",
		        hand_cpp, wsum, auto_cpp, whole, whole * PAIRS_LO / frame, whole * PAIRS_HI / frame, g_mhz, all_like_model);
		fclose(g_result);
	}
	return 0;
}

#ifdef __vita__
static int bench_thread(SceSize args, void* argp)
{
	(void)args;
	(void)argp;
	bench(DATA_DIR, DATA_DIR "result.txt");
	return 0;
}

int main(void)
{
	SceUID fbid = sceKernelAllocMemBlock("fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 0x200000, NULL);
	sceKernelGetMemBlockBase(fbid, (void**)&g_fb);
	for(int i = 0; i < SCREEN_W * SCREEN_H; i++) g_fb[i] = 0xFF201810;
	SceDisplayFrameBuf fb = {sizeof(fb), g_fb, SCREEN_W, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, SCREEN_W, SCREEN_H};
	sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
	scePowerSetArmClockFrequency(444);
	g_mhz = scePowerGetArmClockFrequency();
	say(WHITE, "SM2 VU1 bench : microprogrammes VU1 traduits, sur le CPU de la Vita");
	say(GREY, "CPU %d MHz. Donnees : " DATA_DIR "caps-*.bin", g_mhz);
	SceUID th = sceKernelCreateThread("bench", bench_thread, 0x10000100, 1 << 20, 0, 0, NULL);
	if(th < 0)
		say(RED, "Thread impossible (%08X)", th);
	else
	{
		sceKernelStartThread(th, 0, NULL);
		sceKernelWaitThreadEnd(th, NULL, NULL);
		sceKernelDeleteThread(th);
	}
	say(WHITE, "Termine. Resultats : " DATA_DIR "result.txt. START pour quitter.");
	SceCtrlData pad;
	do
	{
		sceKernelDelayThread(50000);
		sceCtrlPeekBufferPositive(0, &pad, 1);
	} while(!(pad.buttons & SCE_CTRL_START));
	sceKernelExitProcess(0);
	return 0;
}
#else
int main(int argc, char** argv)
{
	if(argc < 2)
	{
		fprintf(stderr, "usage: vubench <caps dir/> [result.txt]\n");
		return 2;
	}
	g_mhz = getenv("VUBENCH_MHZ") ? atoi(getenv("VUBENCH_MHZ")) : 3500;
	return bench(argv[1], argc > 2 ? argv[2] : "result.txt");
}
#endif
