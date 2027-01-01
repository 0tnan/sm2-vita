/* Glue that turns the generated sources (ee2c.py) into a library an emulator
 * can host (ee_native.h): slow-path memory through the host's handlers,
 * indirect calls through a direct table over .text, guards that refuse
 * (ee_bail) and exits unwound back to the host.
 *
 * Exits to the host (quota, instruction left to the emulator, guard) unwind
 * the C stack (ee_go); what the functions left had in their local variables
 * is put back by ee_left.h. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ee_funcs.h"
#include "ee_native.h"
#include "vu0.h"

extern const struct ee_entry ee_entries[];
extern const unsigned ee_nentries;
extern const uint32_t ee_text_lo, ee_text_hi;
extern const uint64_t ee_text_hash_expected;

uintptr_t ee_tab[1 << 20];
#define TAB ee_tab
#include "ee_far.h"
#include "ee_left.h"
#ifndef EE_RAM_REG
char* ee_rb;
ee_state* ee_s;
int32_t ee_quota;
#endif
static char* ram;        /* the RAM of the guest */

static struct ee_host H;
static struct ee_native_stats S;
/* ee_entries by address: one bit per .text word, and the number of those before for each 32 */
#define NDIR ((EE_TEXT_HI - EE_TEXT_LO) >> 2)
static uint32_t marks[(NDIR >> 5) + 1], before[(NDIR >> 5) + 1];
#ifndef EE_RAM_REG
extern ee_pub ee_dir[EE_DIR_N + 1];
#endif
ee_pub ee_dir[EE_DIR_N + 1];
static uint32_t bail_pc;
static int bailed;

uint32_t ee_slow_r8(ee_state* s, uint32_t a) { return H.r8(s, a); }
uint32_t ee_slow_r16(ee_state* s, uint32_t a) { return H.r16(s, a); }
uint32_t ee_slow_r32(ee_state* s, uint32_t a) { return H.r32(s, a); }
uint64_t ee_slow_r64(ee_state* s, uint32_t a) { return H.r64(s, a); }
void ee_slow_r128(ee_state* s, uint32_t a, ee_q* v) { H.r128(s, a, v); }
void ee_slow_w8(ee_state* s, uint32_t a, uint32_t v) { H.w8(s, a, v); }
void ee_slow_w16(ee_state* s, uint32_t a, uint32_t v) { H.w16(s, a, v); }
void ee_slow_w32(ee_state* s, uint32_t a, uint32_t v) { H.w32(s, a, v); }
void ee_slow_w64(ee_state* s, uint32_t a, uint64_t v) { H.w64(s, a, v); }
void ee_slow_w128(ee_state* s, uint32_t a, const ee_q* v) { H.w128(s, a, v); }
enum
{
	VU0_CHANGED, /* since the last check */
	VU0_SAME,    /* as when it was translated */
	VU0_OTHER,
};
void ee_vcallms(ee_state* s, uint32_t entry)
{
	if(*H.vu0_known == VU0_CHANGED) *H.vu0_known = ee_vu0_same(H.vu0_micro) ? VU0_SAME : VU0_OTHER;
#ifdef EE_VU0_CHECK
	/* both ways, and the outcome of the host's */
	static ee_state t;
	static unsigned runs, wrong, by[3];
	t = *s;
	if(*H.vu0_known == VU0_SAME) ee_vu0_run(&t, H.vu0_mem, entry);
	H.vu0_run(s, entry);
	int bad = memcmp(&t.vf[1], &s->vf[1], 31 * 16) || memcmp(&t.vacc, &s->vacc, 16) || t.mf != s->mf || *H.vu0_known != VU0_SAME;
	for(int i = 1; i < 16; i++) bad |= (uint16_t)t.vi[i] != (uint16_t)s->vi[i];
	by[entry == 0 ? 0 : entry == 0x800 ? 1 : 2]++;
	if(bad && wrong++ < 20) fprintf(stderr, "[VU0] %04x: differs, vi1 %x/%x vi15 %x/%x mf %x/%x known %d\n", entry, t.vi[1], s->vi[1], t.vi[15], s->vi[15], t.mf, s->mf, *H.vu0_known);
	/* how far, for the registers' components */
	static unsigned lanes, off, far, regs[33]; static float worst;
	for(int i = 1; i < 33; i++) for(int c = 0; c < 4; c++)
	{
		float x = ((const float*)(i < 32 ? (const void*)&t.vf[i] : (const void*)&t.vacc))[c], y = ((const float*)(i < 32 ? (const void*)&s->vf[i] : (const void*)&s->vacc))[c];
		uint32_t p, q; memcpy(&p, &x, 4); memcpy(&q, &y, 4); lanes++;
		if(p == q) continue;
		float d = x - y, m = y < 0 ? -y : y; if(d < 0) d = -d;
		off++; regs[i]++;
		if(d > 1e-4f * m) { if(far++ < 40) fprintf(stderr, "[VU0] %04x vf%d.%c %08x (%g) for %08x (%g)\n", entry, i, "xyzw"[c], p, x, q, y); }
		else if(m && d / m > worst) worst = d / m;
	}
	runs++;
	if(!(runs & (runs - 1)))
	{
		fprintf(stderr, "[VU0] %u runs (%u %u %u), %u wrong, %u of %u components, %u far, the others within %g; registers", runs, by[0], by[1], by[2], wrong, off, lanes, far, worst);
		for(int i = 1; i < 33; i++) if(regs[i]) fprintf(stderr, " %d:%u", i, regs[i]);
		fprintf(stderr, "\n");
	}
	return;
#endif
	if(*H.vu0_known == VU0_SAME) ee_vu0_run(s, H.vu0_mem, entry);
	else H.vu0_run(s, entry);
}
uint32_t ee_mfc0(ee_state* s, int reg) { return s->cop0[reg]; }
void ee_mtc0(ee_state* s, int reg, uint32_t v) { s->cop0[reg] = v; }

#ifdef EE_SHARE_CHECK /* where the code is left to the emulator, now and then */
#include <stdio.h>
static void ee_share_bail(uint32_t pc)
{
	static struct { uint32_t pc, n; } t[4096];
	static uint32_t total;
	uint32_t i = pc / 4 % 4096;
	while(t[i].n && t[i].pc != pc) i = (i + 1) % 4096;
	t[i].pc = pc;
	t[i].n++;
	if(++total % 20000) return;
	fprintf(stderr, "[BAIL] %u:", total);
	for(i = 0; i < 4096; i++) if(t[i].n * 200 > total) fprintf(stderr, " %08X %u", t[i].pc, t[i].n);
	fprintf(stderr, "\n");
}
#endif

void ee_bail(uint32_t pc)
{
	if(!S.bails++) S.first_bail = pc;
#ifdef EE_SHARE_CHECK
	ee_share_bail(pc);
#endif
	bailed = 1;
	bail_pc = pc;
	ee_go(pc);
}

void ee_bad_resume(void)
{
	if(!S.bad_resume++) S.first_bad = ee_at;
	ee_go(ee_at);
}

static uint32_t distance_walk(uint32_t a0, uint32_t a1, uint32_t a2);
#define DISTANCE_FN 0x0048712Cu /* script native distance(vector3d, vector3d) */
static inline int find(uint32_t a, ee_fn* fn, uint32_t* at, uint32_t* kind)
{
	uint32_t i = (a - EE_TEXT_LO) >> 2;
	if(i >= NDIR || (a & 3) || !(marks[i >> 5] >> (i & 31) & 1)) return 0;
	const struct ee_entry* e = &ee_entries[before[i >> 5] + (uint32_t)__builtin_popcount(marks[i >> 5] & ((1u << (i & 31)) - 1))];
	*fn = e->addr == DISTANCE_FN ? distance_walk : e->fn;
	*kind = e->kind;
	*at = e->at;
	return 1;
}

/* the caller leaves a note of the return address (ee_left.h) */
static void ee_other(uint32_t a0, uint32_t t)
{
	ee_state* s = ee_s;
	ee_fn f;
	uint32_t at, kind;
	s->gpr[4].sd[0] = (int32_t)a0;
	if(find(t, &f, &at, &kind) && !at) /* private: ee2c.py did not see that its address is taken */
	{
		ee_start(s, f, kind);
		return;
	}
	if(!S.left_call++) S.first_left = t;
	ee_go(t);
}

#ifndef EE_RAM_REG
void ee_call(uint32_t a0, uint32_t t)
{
	uint32_t i = (t - EE_TEXT_LO) >> 2;
	ee_dir[i < EE_DIR_N ? i : EE_DIR_N](a0, t);
}
#endif

/* host FPU as Play! runs the EE: round toward zero, denormals flushed */
#if defined(__aarch64__)
typedef uint64_t fpenv;
static inline fpenv fp_enter(void)
{
	uint64_t f;
	__asm__ volatile("mrs %0, fpcr" : "=r"(f));
	__asm__ volatile("msr fpcr, %0" ::"r"(f | (3ull << 22) | (1ull << 24)));
	return f;
}
static inline void fp_leave(fpenv f) { __asm__ volatile("msr fpcr, %0" ::"r"(f)); }
#elif defined(__arm__)
typedef uint32_t fpenv;
static inline fpenv fp_enter(void)
{
	uint32_t f;
	__asm__ volatile("vmrs %0, fpscr" : "=r"(f));
	__asm__ volatile("vmsr fpscr, %0" ::"r"(f | (3u << 22) | (1u << 24)));
	return f;
}
static inline void fp_leave(fpenv f) { __asm__ volatile("vmsr fpscr, %0" ::"r"(f)); }
#else
#error "unsupported host CPU"
#endif

/* added: instructions added by new slices on the way, and breaks: how many times translated code was entered. With them, what
 * some code costs can be known even if a slice ends in the middle of it */
static uint32_t ee_added, ee_breaks;
static int32_t ee_left_at; /* the quota when it was left: what the emulator did meanwhile is not counted */

/* what the host has while translated code runs */
static fpenv host_fp;

#if defined(EE_RAM_REG)
int __attribute__((used)) ee_over_c(int32_t owed)
#else
int __attribute__((noinline)) ee_over(int32_t owed)
#endif
{
	if(!H.next_slice) return 1;
	fp_leave(host_fp);
	const int32_t left = H.next_slice(ee_quota - owed);
	fp_enter();
	if(left <= 0) return 1;
	ee_added += (uint32_t)(left + owed - ee_quota);
	ee_quota = left + owed;
	return *H.stop != 0; /* the game's code was written to: the host looks at that first */
}

void __attribute__((noinline)) ee_list_wait(int on)
{
	if(H.list_wait) H.list_wait(on);
}

void __attribute__((noinline)) ee_list_end(void)
{
	if(!H.list_told || !*H.list_told) return;
	fp_leave(host_fp);
	H.list_end();
	fp_enter();
}

void __attribute__((noinline)) ee_list_free(uint32_t address)
{
	if(!H.list_told || !*H.list_told) return;
	fp_leave(host_fp);
	H.list_free(address);
	fp_enter();
}

void __attribute__((weak)) ee_map_points(int on) { (void)on; } /* the port has its own: src/map_places.cpp */
void __attribute__((weak)) ee_rope(int on, float radius) { (void)on, (void)radius; } /* src/webs.cpp */

/* The blocks of the movements that are open already: src/anims.cpp */
int32_t __attribute__((weak)) ee_anim_find(uint8_t* ram, uint32_t clip, uint32_t src, uint32_t dest, uint32_t frames, uint32_t sp, int32_t time, uint32_t breaks) { return -1; }
void __attribute__((weak)) ee_anim_keep(const uint8_t* ram, uint32_t sp, int32_t time, uint32_t breaks) {}

int __attribute__((noinline)) ee_anim_known(uint32_t clip, uint32_t src, uint32_t dest, uint32_t frames)
{
	const int32_t cost = ee_anim_find((uint8_t*)ee_rb, clip, src, dest, frames, ee_s->gpr[29].w[0], (int32_t)((uint32_t)ee_quota - ee_added), ee_breaks);
	if(cost < 0) return 0;
	ee_quota -= cost;
	return 1;
}

void __attribute__((noinline)) ee_anim_done(void)
{
	ee_anim_keep((const uint8_t*)ee_rb, ee_s->gpr[29].w[0], (int32_t)((uint32_t)ee_quota - ee_added), ee_breaks);
}

void __attribute__((noinline)) ee_main_step(void)
{
	if(!H.main_step) return;
	fp_leave(host_fp);
	H.main_step();
	fp_enter();
}

uint32_t __attribute__((noinline)) ee_ask(uint32_t pc, int ei)
{
	if(!H.ask) return pc;
	fp_leave(host_fp);
	const int32_t left = ee_quota - 1, next = H.ask(pc, ei, left);
	fp_enter();
	if(next == 0) return pc;
	ee_quota = next > 0 ? next : left;
	return next > 0 && !*H.stop ? 0 : pc + 4;
}

#if defined(EE_RAM_REG)
void __attribute__((naked, used)) ee_over_all(void)
{
	__asm__("mov ip, sp\n"
	        "bic ip, ip, #7\n"
	        "sub ip, ip, #24\n"
	        "str sp, [ip]\n"
	        "mov sp, ip\n"
	        "str r1, [sp, #4]\n"
	        "str r2, [sp, #8]\n"
	        "str r3, [sp, #12]\n"
	        "str lr, [sp, #16]\n"
	        "vpush {d16-d31}\n"
	        "vpush {d0-d7}\n"
	        "bl ee_over_c\n"
	        "vpop {d0-d7}\n"
	        "vpop {d16-d31}\n"
	        "ldr r1, [sp, #4]\n"
	        "ldr r2, [sp, #8]\n"
	        "ldr r3, [sp, #12]\n"
	        "ldr lr, [sp, #16]\n"
	        "ldr ip, [sp]\n"
	        "mov sp, ip\n"
	        "bx lr");
}
#endif

static int has(uint32_t pc)
{
	ee_fn f;
	uint32_t at, kind;
	return find(pc, &f, &at, &kind);
}

#ifdef EE_PROFILE
/* Counters of the instrumented build (../port/eeprof.sh), for the bench only: a line "poke ee_profile_want" of its
 * script asks for the file. */
/* libgcov's, without its header in the SDK */
struct gcov_info;
extern void __gcov_info_to_gcda(const struct gcov_info*, void (*)(const char*, void*), void (*)(const void*, unsigned, void*), void* (*)(unsigned, void*), void*);
extern void __gcov_filename_to_gcfn(const char*, void (*)(const void*, unsigned, void*), void*);
volatile uint32_t ee_profile_want;
extern const struct gcov_info* const __start_gcov_infos[];
extern const struct gcov_info* const __stop_gcov_infos[];
static void profile_data(const void* d, unsigned n, void* f) { fwrite(d, 1, n, f); }
static void profile_name(const char* name, void* f) { __gcov_filename_to_gcfn(name, profile_data, f); }
static void* profile_alloc(unsigned n, void* f) { (void)f; return malloc(n); }
static void profile_dump(void)
{
	ee_profile_want = 0;
	FILE* f = fopen("ux0:data/sm2vita/gcda.bin", "wb");
	if(!f) return;
	for(const struct gcov_info* const* i = __start_gcov_infos; i < __stop_gcov_infos; i++)
		__gcov_info_to_gcda(*i, profile_name, profile_data, profile_alloc, f);
	fclose(f);
	fprintf(stderr, "[PROFILE] written\n");
}
#endif

/* what a function needs to be entered at pc: 0 when the host has to do it */
static inline int enter(ee_state* s, uint32_t pc, ee_fn* f, uint32_t* at, uint32_t* kind)
{
	if(!find(pc, f, at, kind) || s->gpr[29].w[0] >= EE_RAM_END || (s->gpr[29].w[1] | s->gpr[31].w[1])) return 0;
#ifdef EE_REFUSE_CHECK
	if(s->quota % 61 == 0) return 0; /* as if the stack was somewhere else, now and then: the host has to go on by itself */
#endif
#ifdef EE_NAR_CHECK
	if(!*at) ee_nar(s, 1 << 4, pc | 1); /* what a function whose address is taken believes: a0 */
#endif
	S.runs++;
	return 1;
}

/* From pc, and on: a function that was resumed ends at its return address, and the one that called it is resumed there.
 * After each stop (end of the quota) there are as many of these as there were calls in progress. */
static int run(void* state, uint32_t pc)
{
#ifdef EE_PROFILE
	if(ee_profile_want) profile_dump();
#endif
	ee_state* s = state;
	ee_fn f;
	uint32_t at, kind;
	if(!ram || !enter(s, pc, &f, &at, &kind)) return EE_RUN_NONE;
	bailed = 0;
	fpenv e = host_fp = fp_enter();
#if defined(EE_RAM_REG)
	/* Vita build: translated code finds the RAM through r9, which the host's
	 * own code (built with -ffixed-r9) and the libraries preserve; the bounds of
	 * the numbers are in d14 and d15, that every function preserves */
	char* rb = ee_rb;
	ee_state* s0 = ee_s;
	int32_t quota0 = ee_quota;
	int32x2_t hi2 = ee_hi2;
	uint32x2_t lo2 = ee_lo2;
	ee_rb = ram;
	EE_CL_SET();
#else
	ee_rb = ram;
#endif
	ee_s = s;
	int result = EE_RUN_OK;
	for(;;)
	{
		int ended;
		ee_added += (uint32_t)(s->quota - ee_left_at), ee_quota = s->quota, ee_breaks++;
		uint32_t to = ee_enter(s, f, at, kind, &ended);
		s->quota = ee_left_at = ee_quota;
		if(bailed)
		{
			s->pc = bail_pc;
			result = EE_RUN_BAIL;
			break;
		}
		s->pc = to;
		/* the end of the slice is looked at in the loops, not when a function ends: the same whether the one that called
		 * it is still there, or was left and has to be entered again */
		if(s->exception || (s->quota <= 0 && (!ended || s->quota < -20000))) break;
		if(to == pc && !ended)
		{
			result = EE_RUN_BAIL; /* left at once */
			break;
		}
		pc = to;
		if(*H.stop || pc == *H.skip_pc || !enter(s, pc, &f, &at, &kind)) break;
	}
#if defined(EE_RAM_REG)
	ee_rb = rb;
	ee_s = s0;
	ee_quota = quota0;
	ee_hi2 = hi2;
	ee_lo2 = lo2;
#endif
	fp_leave(e);
	return result;
}

#ifdef EE_NAR_CHECK
#include <stdio.h>
void ee_nar(ee_state* s, uint32_t mask, uint32_t pc)
{
	static unsigned seen, bad;
	for(int n = 1; n < 32; n++)
		if(mask >> n & 1 && EE_NSX(s->gpr[n].sd[0]) && bad++ < 200)
			fprintf(stderr, "[NAR] %08X r%d = %016llX\n", pc, n, (unsigned long long)s->gpr[n].sd[0]);
	if(!(++seen & 0xFFFFFFF)) fprintf(stderr, "[NAR] %u looked at, %u wrong\n", seen, bad);
}
#endif

/* The scripts make a character walk to a point with
 *     while(distance(where_he_is(), point) > 0.3) wait_one_frame();
 * and the character does not stop there by himself. At the 25 images/s of the
 * PS2 a step is about 20 cm; at 5 to 10 images/s it is longer than the whole
 * zone, so he can step over it and walk on to the wall, and the scene waits
 * forever (end of the pizza missions). For that loop only, recognized by the
 * script words that follow the call, the distance is taken from the way walked
 * since the previous image instead of from its last point. */
#include <stdio.h>
#define WALK_STEP_MAX 4.0f      /* metres: further than that is a teleport */
static ee_fn distance_fn;
static struct walk { uint32_t stack, pc; float to[3], last[3]; } walks[4];
static unsigned walk_next;

static float walk_dist2(const float* a, const float* b)
{
	float x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];
	return x * x + y * y + z * z;
}

static uint32_t distance_walk(uint32_t a0, uint32_t a1, uint32_t a2)
{
	ee_state* s = ee_s;
	uint32_t stack = s->gpr[5].w[0], pc = ee_lw(s, stack + 268), top = ee_lw(s, stack + 260);
	/* push threshold; greater; if false go out; wait; go back */
	if(ee_quota >= EE_OUT && !(pc & 1) && ee_lhu(s, pc) == 0x3A64 && ee_lhu(s, pc + 4) == 0x1A04 && ee_lhu(s, pc + 6) == 0x0454
	    && ee_lhu(s, pc + 8) == 6 && ee_lhu(s, pc + 10) == 0x7E04 && ee_lhu(s, pc + 12) == 0x0654 && ee_lhu(s, pc + 14) >= 0x8000)
	{
		union { uint32_t w[6]; float f[6]; } v;
		union { uint32_t w; float f; } limit;
		struct walk* k = 0;
		float *now = v.f, *to = v.f + 3, near[3];
		for(int i = 0; i < 6; i++) v.w[i] = ee_lw(s, top - 24 + 4 * i);
		limit.w = ee_lw(s, top - 20 + (int16_t)ee_lhu(s, pc + 2));
		for(int i = 0; i < 4; i++)
			if(walks[i].stack == stack && walks[i].pc == pc && !memcmp(walks[i].to, to, 12)) k = &walks[i];
		memcpy(near, now, 12);
		if(k)
		{
			float len2 = walk_dist2(k->last, now), t = 0;
			for(int i = 0; i < 3; i++) t += (to[i] - k->last[i]) * (now[i] - k->last[i]);
			if(len2 > 0 && len2 < WALK_STEP_MAX * WALK_STEP_MAX && t < len2)
				for(int i = 0; i < 3; i++) near[i] = k->last[i] + (now[i] - k->last[i]) * (t > 0 ? t / len2 : 0);
		}
		else
		{
			k = &walks[walk_next++ & 3];
			k->stack = stack;
			k->pc = pc;
			memcpy(k->to, to, 12);
		}
		memcpy(k->last, now, 12);
		if(walk_dist2(near, to) <= limit.f * limit.f)
		{
			k->stack = 0; /* arrived: the loop ends here */
			if(walk_dist2(now, to) > limit.f * limit.f)
			{
				fprintf(stderr, "[WALK] stepped over %.2f %.2f %.2f, now at %.2f %.2f %.2f: arrived\n", to[0], to[1], to[2], now[0], now[1], now[2]);
				memcpy(v.f, near, 12);
				for(int i = 0; i < 3; i++) ee_sw(s, top - 24 + 4 * i, v.w[i]);
			}
		}
	}
	return distance_fn(a0, a1, a2);
}

static void set_host(const struct ee_host* h)
{
	H = *h;
	/* the table is there: the RAM must be in one piece, translated code only knows where it starts */
	ram = (char*)ee_tab[0];
	for(uint32_t p = 0; p < EE_RAM_END >> 12; p++)
		if(ee_tab[p] != ee_tab[0]) ram = 0;
	if(!ram) fprintf(stderr, "[EENATIVE] the RAM is not in one piece: native code off\n");
}

static struct ee_native_api api;

const struct ee_native_api* ee_native_get(void)
{
	if(!api.version)
	{
		uint32_t nf = 0;
		for(uint32_t i = 0; i <= EE_DIR_N; i++) ee_dir[i] = ee_other;
		for(unsigned k = 0; k < ee_nentries; k++)
		{
			const struct ee_entry* e = &ee_entries[k];
			uint32_t i = (e->addr - EE_TEXT_LO) >> 2;
			if(i >= NDIR) continue;
			if(!marks[i >> 5]) before[i >> 5] = k;
			marks[i >> 5] |= 1u << (i & 31);
			if(e->at) continue;
			nf++;
			if(e->addr == DISTANCE_FN) distance_fn = e->fn;
			if(!(e->kind & EE_PRIVATE)) ee_dir[i] = (ee_pub)(e->addr == DISTANCE_FN ? distance_walk : e->fn);
		}
		api.state_size = sizeof(ee_state);
		api.text_lo = ee_text_lo;
		api.text_hi = ee_text_hi;
		api.text_hash = ee_text_hash_expected;
		api.tab = TAB;
		api.nfuncs = nf;
		api.nentries = ee_nentries;
		api.set_host = set_host;
		api.has = has;
		api.run = run;
		api.stats = &S;
		api.version = EE_NATIVE_VERSION;
	}
	return &api;
}

#ifdef EE_SHARE_CHECK
#include <stdio.h>
void ee_share_bad(const char* fn, int line, uint32_t a, const void* h)
{
	static unsigned n;
	if(n++ < 40 || !(n & (n - 1))) fprintf(stderr, "[SHARE] %u: %s line %d: address %08X, host %p\n", n, fn, line, a, h);
}
#endif
