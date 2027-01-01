/* SM2 EE bench: runs the statically recompiled EE functions (ee2c.py) on the
 * CPU over the captures packed by vitapack.py, checks every result against
 * Play!'s and times it. Built for the PS Vita (vitasdk, ./build.sh) and for
 * the Mac (./build.sh mac) to check the pack and the logic before a run on
 * the console.
 *
 * Vita: data in ux0:data/sm2ee/ (sm2ee.pak in, result.txt out), text on
 * screen, CPU at 444 MHz. Mac: eebench <sm2ee.pak>, text on stdout. */
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ee_funcs.h"

#ifdef __vita__
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <malloc.h>
#include "font.h"
#define DATA_DIR "ux0:data/sm2ee/"
#else
#include <time.h>
#endif

#define RAM_SIZE (32u << 20)
#define SPR_SIZE (16u << 10)
#define STATE_SIZE 1524u
#define EE_PER_FRAME 1.17e6 /* EE instructions per game frame in the city (Play! profile) */

/* ---- runtime for the generated code (as ../a9rt.c, without Play!) -------- */
struct ee_entry
{
	uint32_t addr;
	ee_fn fn;
	uint32_t at;
};
extern const struct ee_entry ee_entries[];
extern const unsigned ee_nentries;
extern const uint32_t ee_text_lo, ee_text_hi;

/* page table right before the state (EE_TAB_BEFORE_STATE), base in r9 on
 * the Vita (EE_TAB_REG) */
static struct
{
	uintptr_t tab[1 << 20];
	ee_state st;
} M __attribute__((aligned(16)));
#ifndef EE_TAB_REG
uintptr_t ee_tab[1 << 20];
#endif

static unsigned hw, bails, bad_resume, left;
static uint32_t hw_first, left_first;
static void hwacc(uint32_t a)
{
	if(!hw++) hw_first = a;
}
uint32_t ee_slow_r8(ee_state* s, uint32_t a) { (void)s; hwacc(a); return 0; }
uint32_t ee_slow_r16(ee_state* s, uint32_t a) { (void)s; hwacc(a); return 0; }
uint32_t ee_slow_r32(ee_state* s, uint32_t a) { (void)s; hwacc(a); return 0; }
uint64_t ee_slow_r64(ee_state* s, uint32_t a) { (void)s; hwacc(a); return 0; }
void ee_slow_r128(ee_state* s, uint32_t a, ee_q* v) { (void)s; hwacc(a); memset(v, 0, 16); }
void ee_slow_w8(ee_state* s, uint32_t a, uint32_t v) { (void)s; (void)v; hwacc(a); }
void ee_slow_w16(ee_state* s, uint32_t a, uint32_t v) { (void)s; (void)v; hwacc(a); }
void ee_slow_w32(ee_state* s, uint32_t a, uint32_t v) { (void)s; (void)v; hwacc(a); }
void ee_slow_w64(ee_state* s, uint32_t a, uint64_t v) { (void)s; (void)v; hwacc(a); }
void ee_slow_w128(ee_state* s, uint32_t a, const ee_q* v) { (void)s; (void)v; hwacc(a); }
uint32_t ee_mfc0(ee_state* s, int reg) { return s->cop0[reg]; }
void ee_mtc0(ee_state* s, int reg, uint32_t v) { s->cop0[reg] = v; }
void ee_bail(ee_state* s, uint32_t pc)
{
	bails++;
	s->pc = pc | 1;
}
void ee_bad_resume(ee_state* s, uint32_t at)
{
	bad_resume++;
	s->pc = at | 1;
}

static ee_fn* dir_fn;
static uint8_t* dir_res;
static uint32_t ndir;

static inline int find(uint32_t a, ee_fn* fn, uint32_t* at)
{
	uint32_t i = (a - ee_text_lo) >> 2;
	if(i >= ndir || (a & 3) || !dir_fn[i]) return 0;
	*fn = dir_fn[i];
	*at = dir_res[i] ? a : 0;
	return 1;
}
void ee_call(ee_state* s, uint32_t t)
{
	ee_fn f;
	uint32_t at;
	if(find(t, &f, &at))
	{
		f(s, at);
		return;
	}
	if(!left++) left_first = t;
	s->pc = t | 1;
}
void ee_jump(ee_state* s, uint32_t t)
{
	ee_fn f;
	uint32_t at;
	if(find(t, &f, &at))
		f(s, at);
	else
	{
		if(!left++) left_first = t;
		s->pc = t | 1;
	}
}

static void build_dir(void)
{
	ndir = (ee_text_hi - ee_text_lo) >> 2;
	dir_fn = calloc(ndir, sizeof(ee_fn));
	dir_res = calloc(ndir, 1);
	for(unsigned k = 0; k < ee_nentries; k++)
	{
		const struct ee_entry* e = &ee_entries[k];
		uint32_t i = (e->addr - ee_text_lo) >> 2;
		if(i >= ndir) continue;
		if(!dir_fn[i] || (!e->at && dir_res[i]))
		{
			dir_fn[i] = e->fn;
			dir_res[i] = e->at != 0;
		}
	}
}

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

/* scrolling text: the last ROWS lines */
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

/* newlib's heap: two 32 MB RAM images, tables, patches */
int _newlib_heap_size_user = 128 * 1024 * 1024;
static void* big_alloc(const char* name, uint32_t size)
{
	(void)name;
	return memalign(64, size);
}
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
static void* big_alloc(const char* name, uint32_t size)
{
	(void)name;
	return calloc(1, size);
}
#endif

/* host FPU as Play! runs the EE: round toward zero, denormals flushed */
#if defined(__arm__)
static inline uint32_t fp_enter(void)
{
	uint32_t f;
	__asm__ volatile("vmrs %0, fpscr" : "=r"(f));
	__asm__ volatile("vmsr fpscr, %0" ::"r"((3u << 22) | (1u << 24)));
	return f;
}
static inline void fp_leave(uint32_t f) { __asm__ volatile("vmsr fpscr, %0" ::"r"(f)); }
#elif defined(__aarch64__)
static inline uint64_t fp_enter(void)
{
	uint64_t f;
	__asm__ volatile("mrs %0, fpcr" : "=r"(f));
	__asm__ volatile("msr fpcr, %0" ::"r"(f | (3ull << 22) | (1ull << 24)));
	return f;
}
static inline void fp_leave(uint64_t f) { __asm__ volatile("msr fpcr, %0" ::"r"(f)); }
#endif

/* ---- pack ------------------------------------------------------------- */
struct run
{
	uint32_t first, count;
	const uint32_t* data;
};
struct patch
{
	uint32_t n;
	struct run* runs;
	uint32_t* words;
};

static int rd(FILE* f, void* p, size_t n) { return fread(p, 1, n, f) == n; }

/* reads a patch; dst/dst2 (optional) get it applied, else it is kept */
static int read_patch(FILE* f, uint32_t limit, uint32_t* dst, uint32_t* dst2, struct patch* keep)
{
	uint32_t n;
	if(!rd(f, &n, 4)) return 0;
	if(keep)
	{
		keep->n = n;
		keep->runs = malloc(sizeof(struct run) * (n ? n : 1));
		keep->words = NULL;
	}
	size_t used = 0, cap = 0;
	for(uint32_t r = 0; r < n; r++)
	{
		uint32_t h[2];
		if(!rd(f, h, 8) || h[0] + h[1] > limit / 4) return 0;
		if(dst)
		{
			if(!rd(f, dst + h[0], h[1] * 4)) return 0;
			if(dst2) memcpy(dst2 + h[0], dst + h[0], h[1] * 4);
		}
		else
		{
			if(used + h[1] > cap)
			{
				cap = (used + h[1]) * 2 + 256;
				keep->words = realloc(keep->words, cap * 4);
			}
			if(!rd(f, keep->words + used, h[1] * 4)) return 0;
			keep->runs[r].first = h[0];
			keep->runs[r].count = h[1];
			keep->runs[r].data = (const uint32_t*)(uintptr_t)used; /* offset until words stop moving */
			used += h[1];
		}
	}
	if(keep)
		for(uint32_t r = 0; r < n; r++) keep->runs[r].data = keep->words + (uintptr_t)keep->runs[r].data;
	return 1;
}

static void free_patch(struct patch* p)
{
	free(p->runs);
	free(p->words);
	p->runs = NULL;
	p->words = NULL;
}

/* ---- checks ----------------------------------------------------------- */
/* same fields as a9ee.py compare(): GPRs (128 bits), HI/LO, SA, FPRs, ACC,
 * FCR31.C, VF1-31, VU ACC, Q, VI */
static int state_diff(const uint8_t* a, const uint8_t* b, char* why, size_t n)
{
	static const struct
	{
		const char* name;
		uint32_t off, len;
	} f[] = {{"gpr", 32, 496}, {"hi/lo", 528, 32}, {"sa", 560, 4}, {"fpr", 704, 128}, {"fpacc", 832, 4},
	         {"vf", 864, 496}, {"vacc", 1376, 16}, {"q", 1424, 4}, {"vi", 1460, 64}};
	int bad = 0;
	why[0] = 0;
	for(unsigned k = 0; k < sizeof(f) / sizeof(f[0]); k++)
		if(memcmp(a + f[k].off, b + f[k].off, f[k].len))
		{
			bad = 1;
			snprintf(why + strlen(why), n - strlen(why), "%s ", f[k].name);
		}
	uint32_t fa, fb;
	memcpy(&fa, a + 836, 4);
	memcpy(&fb, b + 836, 4);
	if((fa ^ fb) & 0x800000)
	{
		bad = 1;
		snprintf(why + strlen(why), n - strlen(why), "fcc ");
	}
	return bad;
}

/* words of `cur` that differ from `in` must be the patch's; returns bad words */
static uint32_t mem_diff(const uint32_t* cur, const uint32_t* in, uint32_t size, const struct patch* out, uint8_t* covered)
{
	uint32_t bad = 0;
	for(uint32_t r = 0; r < out->n; r++)
	{
		const struct run* x = &out->runs[r];
		for(uint32_t k = 0; k < x->count; k++)
		{
			if(cur[x->first + k] != x->data[k]) bad++;
			covered[(x->first + k) >> 3] |= 1 << ((x->first + k) & 7);
		}
	}
	for(uint32_t p = 0; p < size / 4; p += 1024)
	{
		uint32_t n = size / 4 - p < 1024 ? size / 4 - p : 1024;
		if(!memcmp(cur + p, in + p, n * 4)) continue;
		for(uint32_t k = p; k < p + n; k++)
			if(cur[k] != in[k] && !(covered[k >> 3] >> (k & 7) & 1)) bad++;
	}
	for(uint32_t r = 0; r < out->n; r++)
	{
		const struct run* x = &out->runs[r];
		for(uint32_t k = 0; k < x->count; k++) covered[(x->first + k) >> 3] = 0;
	}
	return bad;
}

/* back to the input: the patch's words, or (after a mismatch) every page */
static void restore(uint32_t* cur, const uint32_t* in, uint32_t size, const struct patch* out, int full)
{
	if(full)
	{
		for(uint32_t p = 0; p < size / 4; p += 1024)
		{
			uint32_t n = size / 4 - p < 1024 ? size / 4 - p : 1024;
			if(memcmp(cur + p, in + p, n * 4)) memcpy(cur + p, in + p, n * 4);
		}
		return;
	}
	for(uint32_t r = 0; r < out->n; r++)
	{
		const struct run* x = &out->runs[r];
		memcpy(cur + x->first, in + x->first, x->count * 4);
	}
}

static void map_pages(uint32_t* ram, uint32_t* spr)
{
	uintptr_t* tab = M.tab;
#ifndef EE_TAB_REG
	tab = ee_tab;
#endif
	memset(tab, 0, sizeof(M.tab));
	static const uint32_t bases[] = {0x00000000, 0x20000000, 0x30000000, 0x80000000};
	for(unsigned b = 0; b < 4; b++)
		for(uint32_t p = 0; p < RAM_SIZE >> 12; p++)
			tab[(bases[b] >> 12) + p] = (uintptr_t)ram - bases[b];
	for(uint32_t p = 0; p < SPR_SIZE >> 12; p++) tab[(0x70000000 >> 12) + p] = (uintptr_t)spr - 0x70000000u;
}

static void call_native(ee_fn f)
{
#ifdef EE_TAB_REG
	ee_tb = M.tab;
#endif
	f(&M.st, 0);
}

/* ---- bench ------------------------------------------------------------ */
static int bench(const char* pak_path, const char* result_path)
{
	FILE* f = fopen(pak_path, "rb");
	if(!f)
	{
		say(RED, "Fichier introuvable : %s", pak_path);
		return 1;
	}
	static char iobuf[1 << 20];
	setvbuf(f, iobuf, _IOFBF, sizeof(iobuf));
	char magic[8];
	uint32_t hdr[4];
	if(!rd(f, magic, 8) || memcmp(magic, "SM2EEPK1", 8) || !rd(f, hdr, 16) || hdr[1] != RAM_SIZE || hdr[2] != SPR_SIZE ||
	   hdr[3] != STATE_SIZE)
	{
		say(RED, "Paquet illisible : %s", pak_path);
		return 1;
	}
	uint32_t ncaps = hdr[0];
	uint32_t* in_ram = big_alloc("in_ram", RAM_SIZE);
	uint32_t* ram = big_alloc("ram", RAM_SIZE);
	uint8_t* covered = calloc(1, RAM_SIZE / 32);
	static uint32_t in_spr[SPR_SIZE / 4], spr[SPR_SIZE / 4];
	static uint8_t st_in[STATE_SIZE], st_out[STATE_SIZE];
	if(!in_ram || !ram || !covered)
	{
		say(RED, "Pas assez de memoire");
		return 1;
	}
	say(GREY, "Chargement de la memoire de base (%u captures)...", ncaps);
	memset(in_ram, 0, RAM_SIZE);
	if(!read_patch(f, RAM_SIZE, in_ram, NULL, NULL))
	{
		say(RED, "Paquet tronque");
		return 1;
	}
	memcpy(ram, in_ram, RAM_SIZE);
	map_pages(ram, spr);
	build_dir();
	g_result = fopen(result_path, "w");
	if(g_result)
		fprintf(g_result, "# capture  MIPS  first_us  best_us  reps  cycles/MIPS(best)  result   (CPU %d MHz)\n", g_mhz);

	uint32_t ok = 0, done = 0;
	double tot_cyc = 0, tot_mips = 0, tot_cold = 0;
	for(uint32_t c = 0; c < ncaps; c++)
	{
		char name[48];
		uint32_t meta[4];
		struct patch ram_out = {0}, spr_out = {0};
		if(!rd(f, name, 48) || !rd(f, meta, 16) || !rd(f, st_in, STATE_SIZE) || !rd(f, st_out, STATE_SIZE) ||
		   !read_patch(f, RAM_SIZE, in_ram, ram, NULL) || !read_patch(f, SPR_SIZE, in_spr, NULL, NULL) ||
		   !read_patch(f, RAM_SIZE, NULL, NULL, &ram_out) || !read_patch(f, SPR_SIZE, NULL, NULL, &spr_out))
		{
			say(RED, "Paquet tronque a la capture %u", c);
			break;
		}
		name[47] = 0;
		uint32_t func = meta[0];
		double mips = meta[1] + 4294967296.0 * meta[2];
		uint32_t ret;
		memcpy(&ret, st_in + 16 + 31 * 16, 4);
		ee_fn fn;
		uint32_t at;
		if(!find(func, &fn, &at) || at)
		{
			say(RED, "%s : fonction %08X absente du programme", name, func);
			free_patch(&ram_out);
			free_patch(&spr_out);
			continue;
		}
		memcpy(spr, in_spr, SPR_SIZE);

		/* first run: cold caches, result checked */
		hw = bails = bad_resume = left = 0;
		memcpy(&M.st, st_in, STATE_SIZE);
		M.st.quota = 0x3FFFFFFF;
		uint64_t t0 = now_us();
		__typeof__(fp_enter()) fe = fp_enter();
		call_native(fn);
		fp_leave(fe);
		uint64_t first = now_us() - t0;
		char why[160] = "";
		int bad = 0;
		if((M.st.pc & ~1u) != ret || (M.st.pc & 1))
		{
			bad = 1;
			snprintf(why, sizeof(why), "retour a %08X ", M.st.pc);
		}
		char sw[96];
		if(state_diff((const uint8_t*)&M.st, st_out, sw, sizeof(sw)))
		{
			bad = 1;
			snprintf(why + strlen(why), sizeof(why) - strlen(why), "%s", sw);
		}
		uint32_t bw = mem_diff(ram, in_ram, RAM_SIZE, &ram_out, covered);
		uint32_t bs = mem_diff(spr, in_spr, SPR_SIZE, &spr_out, covered);
		if(bw || bs)
		{
			bad = 1;
			snprintf(why + strlen(why), sizeof(why) - strlen(why), "%u mots RAM %u SPR ", bw, bs);
		}
		if(hw) snprintf(why + strlen(why), sizeof(why) - strlen(why), "(materiel %u, %08X) ", hw, hw_first);
		if(bails || bad_resume || left)
			snprintf(why + strlen(why), sizeof(why) - strlen(why), "(gardes %u, reprises %u, sorties %u) ", bails,
			         bad_resume, left);
		restore(ram, in_ram, RAM_SIZE, &ram_out, bad);
		restore(spr, in_spr, SPR_SIZE, &spr_out, bad);

		/* timing: repeats of (restore + run) minus repeats of restore alone */
		double best = first;
		uint32_t reps = 0;
		if(!bad)
		{
			reps = first > 0 ? (uint32_t)(20000.0 / first) : 20000;
			if(reps < 3) reps = 3;
			if(reps > 20000) reps = 20000;
			uint64_t a = now_us();
			for(uint32_t r = 0; r < reps; r++)
			{
				memcpy(&M.st, st_in, STATE_SIZE);
				M.st.quota = 0x3FFFFFFF;
				fe = fp_enter();
				call_native(fn);
				fp_leave(fe);
				restore(ram, in_ram, RAM_SIZE, &ram_out, 0);
				restore(spr, in_spr, SPR_SIZE, &spr_out, 0);
			}
			uint64_t b = now_us();
			for(uint32_t r = 0; r < reps; r++)
			{
				memcpy(&M.st, st_in, STATE_SIZE);
				M.st.quota = 0x3FFFFFFF;
				fe = fp_enter();
				fp_leave(fe);
				restore(ram, in_ram, RAM_SIZE, &ram_out, 0);
				restore(spr, in_spr, SPR_SIZE, &spr_out, 0);
				__asm__ volatile("" ::: "memory");
			}
			uint64_t e = now_us();
			double run_us = ((double)(b - a) - (double)(e - b)) / reps;
			best = run_us > 0 ? run_us : 0;
			ok++;
			tot_cyc += best * g_mhz;
			tot_mips += mips;
			tot_cold += first * g_mhz;
		}
		done++;
		double cpm = mips > 0 ? best * g_mhz / mips : 0;
		if(bad)
			say(RED, "%-15s %7.0f MIPS  DIFF %s", name, mips, why);
		else
			say(GREEN, "%-15s %7.0f MIPS %9.1f us %6.2f cycles/instr %s", name, mips, best, cpm, why);
		if(g_result)
			fprintf(g_result, "%s %.0f %llu %.3f %u %.3f %s %s\n", name, mips, (unsigned long long)first, best, reps,
			        cpm, bad ? "DIFF" : "ok", why);
		free_patch(&ram_out);
		free_patch(&spr_out);
	}
	fclose(f);
	double cpm = tot_mips > 0 ? tot_cyc / tot_mips : 0;
	double core = cpm * EE_PER_FRAME * 30 / (g_mhz * 1e6);
	say(WHITE, "");
	say(ok + 1 >= done ? GREEN : RED, "%u/%u captures identiques a Play! (attendu : 130/131)", ok, done);
	say(YELLOW, "%.2f cycles par instruction MIPS (modele A9 : 5,2 a 7,5), %.2f a froid", cpm,
	    tot_mips > 0 ? tot_cold / tot_mips : 0);
	say(YELLOW, "EE en ville a 30 images/s : %.0f %% d'un coeur a %d MHz", 100 * core, g_mhz);
	if(g_result)
	{
		fprintf(g_result, "# %u/%u identical, %.3f cycles/MIPS (best), %.3f cold, CPU %d MHz, EE core share at 30 fps %.3f\n",
		        ok, done, cpm, tot_mips > 0 ? tot_cold / tot_mips : 0, g_mhz, core);
		fclose(g_result);
	}
	return 0;
}

#ifdef __vita__
static int bench_thread(SceSize args, void* argp)
{
	(void)args;
	(void)argp;
	bench(DATA_DIR "sm2ee.pak", DATA_DIR "result.txt");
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
	say(WHITE, "SM2 EE bench : code EE recompile, execute sur le CPU de la Vita");
	say(GREY, "CPU %d MHz. Donnees : " DATA_DIR "sm2ee.pak", g_mhz);

	/* deep native call chains: a big stack */
	SceUID th = sceKernelCreateThread("bench", bench_thread, 0x10000100, 4 << 20, 0, 0, NULL);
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
		fprintf(stderr, "usage: eebench <sm2ee.pak> [result.txt]\n");
		return 2;
	}
	g_mhz = getenv("EEBENCH_MHZ") ? atoi(getenv("EEBENCH_MHZ")) : 3500;
	return bench(argv[1], argc > 2 ? argv[2] : "result.txt");
}
#endif
