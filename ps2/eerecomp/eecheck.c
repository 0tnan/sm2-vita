/* Runs translated EE functions on states captured in Play! (SM2_EE_CAP) and
 * compares the result with Play!'s.
 *
 *   eecheck cap_F_k.in.gz [...]      (the matching .out.gz is read beside it)
 *
 * The state, RAM and scratchpad at entry come from the .in capture; the
 * function runs natively (rounding toward zero, denormals flushed, as Play!
 * sets the host FPU) until it returns to the caller; registers, RAM and SPR
 * are then compared with the .out capture. Hardware register accesses are
 * counted (reads return 0): a capture that touches them is not comparable.
 * What is under the stack at the end does not count: translated code does not
 * write there what its functions have to give back (ee_left.h).
 * EE_TEMPS=1: for the usual code, that does not store the temporaries that
 * nobody reads any more: they are not compared.
 * EE_LEAVE=n: with ee2c.py --leave, leaves one time out of n.
 * EE_SLICE=n: time slices of 1 to n instructions, to leave and enter the code
 * again as often as possible. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <zlib.h>
#include "ee_ops.h"
#include "ee_funcs.h"

#define RAM_SIZE (64u << 20) /* Play!'s EE_RAM_SIZE (room for arcade boards); a retail game uses 32 MB */
#define SPR_SIZE (16u << 10)

_Static_assert(offsetof(ee_state, gpr) == 16, "gpr");
_Static_assert(offsetof(ee_state, hi) == 528, "hi");
_Static_assert(offsetof(ee_state, sa) == 560, "sa");
_Static_assert(offsetof(ee_state, cop0) == 564, "cop0");
_Static_assert(offsetof(ee_state, fpr) == 704, "fpr");
_Static_assert(offsetof(ee_state, fcsr) == 836, "fcsr");
_Static_assert(offsetof(ee_state, vf) == 848, "vf");
_Static_assert(offsetof(ee_state, vacc) == 1376, "vacc");
_Static_assert(offsetof(ee_state, q) == 1424, "q");
_Static_assert(offsetof(ee_state, vi) == 1460, "vi");

extern const struct ee_entry ee_entries[];
extern const unsigned ee_nentries;

uintptr_t ee_tab[1 << 20];
char* ee_rb;
ee_state* ee_s;
int32_t ee_quota;
uint32_t ee_ask(uint32_t pc, int ei) { return pc; }
void ee_list_wait(int on) { (void)on; }
void ee_list_end(void) {}
void ee_list_free(uint32_t address) { (void)address; }
void ee_main_step(void) {}
void ee_map_points(int on) { (void)on; }
void ee_rope(int on, float radius) { (void)on, (void)radius; }
int ee_anim_known(uint32_t clip, uint32_t src, uint32_t dest, uint32_t frames) { (void)clip, (void)src, (void)dest, (void)frames; return 0; }
void ee_anim_done(void) {}
/* EE_OVER=n: at the end of a slice the code goes on in place, but for one time out of n */
static int over_n, slice_n;
static uint32_t over_given, overs;
int ee_over(int32_t owed)
{
	if(!over_n || rand() % over_n == 0) return 1;
	int32_t q = 1 + rand() % slice_n;
	overs++;
	over_given += q - (ee_quota - owed);
	ee_quota = q + owed;
	return 0;
}
#include "ee_far.h"
#include "ee_left.h"
static int leave_n;
int ee_leave_now(void) { return leave_n && rand() % leave_n == 0; }
static unsigned hw_r, hw_w, left_native;
static uint32_t hw_first, left_at;
uint64_t ee_ncalls;
#ifdef EE_TRACE
static FILE* ee_tracef;
void ee_blk(uint32_t a)
{
	if(ee_tracef) fprintf(ee_tracef, "%08X\n", a);
}
#endif

static void hw(uint32_t a, int w)
{
	if(!hw_r && !hw_w) hw_first = a;
	if(w)
		hw_w++;
	else
		hw_r++;
}
uint32_t ee_slow_r8(ee_state* s, uint32_t a) { (void)s; hw(a, 0); return 0; }
uint32_t ee_slow_r16(ee_state* s, uint32_t a) { (void)s; hw(a, 0); return 0; }
uint32_t ee_slow_r32(ee_state* s, uint32_t a) { (void)s; hw(a, 0); return 0; }
uint64_t ee_slow_r64(ee_state* s, uint32_t a) { (void)s; hw(a, 0); return 0; }
void ee_slow_r128(ee_state* s, uint32_t a, ee_q* v) { (void)s; hw(a, 0); memset(v, 0, 16); }
void ee_slow_w8(ee_state* s, uint32_t a, uint32_t v) { (void)s; (void)v; hw(a, 1); }
void ee_slow_w16(ee_state* s, uint32_t a, uint32_t v) { (void)s; (void)v; hw(a, 1); }
void ee_slow_w32(ee_state* s, uint32_t a, uint32_t v) { (void)s; (void)v; hw(a, 1); }
void ee_slow_w64(ee_state* s, uint32_t a, uint64_t v) { (void)s; (void)v; hw(a, 1); }
void ee_slow_w128(ee_state* s, uint32_t a, const ee_q* v) { (void)s; (void)v; hw(a, 1); }
uint32_t ee_mfc0(ee_state* s, int reg) { return s->cop0[reg]; }
void ee_mtc0(ee_state* s, int reg, uint32_t v) { s->cop0[reg] = v; }
static unsigned bails;
static uint32_t bail_at;
void ee_bail(uint32_t pc)
{
	if(!bails++) bail_at = pc;
	ee_go(pc);
}
void ee_bad_resume(void)
{
	fprintf(stderr, "bad resume %08X\n", ee_at);
	ee_go(ee_at);
}

void ee_vcallms(ee_state* s, uint32_t entry)
{
	(void)s;
	static int told;
	if(!told++) fprintf(stderr, "a VU0 program is called: not run here\n");
}

static uint32_t kind;
static ee_fn lookup(uint32_t a, uint32_t at)
{
	unsigned lo = 0, hi = ee_nentries;
	while(lo < hi)
	{
		unsigned m = (lo + hi) / 2;
		if(ee_entries[m].addr < a)
			lo = m + 1;
		else
			hi = m;
	}
	for(; lo < ee_nentries && ee_entries[lo].addr == a; lo++)
		if(ee_entries[lo].at == at)
		{
			kind = ee_entries[lo].kind;
			return ee_entries[lo].fn;
		}
	return 0;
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

/* indirect call: native when the target is a known entry, otherwise the
 * emulator would take over (s->pc = target) */
static FILE* calls_out; /* EE_CALLS=file: indirect call targets, for a9 builds */
void ee_call(uint32_t a0, uint32_t t)
{
	ee_fn f = lookup(t, 0);
	ee_ncalls++;
	if(calls_out) fprintf(calls_out, "%08X\n", t);
	ee_s->gpr[4].sd[0] = (int32_t)a0;
	if(f && kind & EE_PRIVATE) fprintf(stderr, "indirect call of the private %08X\n", t);
	if(f)
	{
		ee_start(ee_s, f, kind);
		return;
	}
	if(!left_native) left_at = t;
	left_native++;
	ee_go(t);
}

typedef struct
{
	uint32_t magic, func, ssize, flags, ilo, ihi, pad[2];
} cap_hdr;

static int load(const char* path, cap_hdr* h, uint8_t* st, size_t stmax, uint8_t* ram, uint8_t* spr)
{
	gzFile f = gzopen(path, "rb");
	if(!f) return -1;
	gzbuffer(f, 1 << 20);
	int ok = gzread(f, h, sizeof(*h)) == (int)sizeof(*h) && h->magic == 0x31434545;
	uint8_t* tmp = malloc(h->ssize);
	ok = ok && gzread(f, tmp, h->ssize) == (int)h->ssize;
	memcpy(st, tmp, h->ssize < stmax ? h->ssize : stmax);
	free(tmp);
	ok = ok && (!h->pad[0] || h->pad[0] == RAM_SIZE);
	ok = ok && gzread(f, ram, RAM_SIZE) == (int)RAM_SIZE && gzread(f, spr, SPR_SIZE) == (int)SPR_SIZE;
	gzclose(f);
	return ok ? 0 : -1;
}

static void map(uint8_t* ram, uint8_t* spr)
{
	memset(ee_tab, 0, sizeof(ee_tab));
	static const uint32_t bases[] = {0x00000000u, 0x20000000u, 0x30000000u, 0x80000000u};
	for(int b = 0; b < 4; b++)
		for(uint32_t o = 0; o < RAM_SIZE; o += 4096)
			ee_tab[(bases[b] + o) >> 12] = (uintptr_t)ram + o - (bases[b] + o);
	for(uint32_t o = 0; o < SPR_SIZE; o += 4096)
		ee_tab[(0x70000000u + o) >> 12] = (uintptr_t)spr + o - (0x70000000u + o);
}

static uint64_t fpcr_set(uint64_t v)
{
	uint64_t old;
	__asm__ volatile("mrs %0, fpcr" : "=r"(old));
	__asm__ volatile("msr fpcr, %0" ::"r"(v));
	return old;
}

static int cmp_words(const char* what, const uint8_t* a, const uint8_t* b, uint32_t size, uint32_t base, const uint8_t* before)
{
	int n = 0;
	for(uint32_t o = 0; o < size; o += 4)
	{
		uint32_t x, y;
		memcpy(&x, a + o, 4);
		memcpy(&y, b + o, 4);
		if(x == y) continue;
		if(n < 8)
		{
			uint32_t z;
			memcpy(&z, before + o, 4);
			printf("    %s %08X: native %08X play %08X (was %08X)\n", what, base + o, x, y, z);
		}
		n++;
	}
	return n;
}

static int check(const char* in)
{
	static uint8_t *ram, *spr, *ram0, *spr0, *ramx, *sprx;
	if(!ram)
	{
		ram = malloc(RAM_SIZE), spr = malloc(SPR_SIZE), ram0 = malloc(RAM_SIZE), spr0 = malloc(SPR_SIZE);
		ramx = malloc(RAM_SIZE), sprx = malloc(SPR_SIZE);
	}
	static ee_state s, sx;
	cap_hdr h, hx;
	memset(&s, 0, sizeof(s));
	if(load(in, &h, (uint8_t*)&s, sizeof(s), ram, spr))
	{
		printf("%s: unreadable\n", in);
		return 1;
	}
	char out[1024];
	snprintf(out, sizeof(out), "%s", in);
	char* dot = strstr(out, ".in.gz");
	if(!dot) return 1;
	strcpy(dot, ".out.gz");
	memset(&sx, 0, sizeof(sx));
	if(load(out, &hx, (uint8_t*)&sx, sizeof(sx), ramx, sprx))
	{
		printf("%s: no exit capture\n", in);
		return 1;
	}
	memcpy(ram0, ram, RAM_SIZE);
	memcpy(spr0, spr, SPR_SIZE);
	map(ram, spr);
	ee_fn f = lookup(h.func, 0);
	if(!f)
	{
		printf("%s: %08X not translated\n", in, h.func);
		return 1;
	}
	uint32_t ret = s.gpr[31].w[0], sp0 = s.gpr[29].w[0], at = 0, times = 0, count = 0;
	int slice = slice_n = getenv("EE_SLICE") ? atoi(getenv("EE_SLICE")) : 0, ended;
	over_n = slice && getenv("EE_OVER") ? atoi(getenv("EE_OVER")) : 0;
	over_given = overs = 0;
	hw_r = hw_w = left_native = bails = 0;
	ee_ncalls = 0;
	uint64_t old = fpcr_set(0);
	fpcr_set((old & ~(3ull << 22)) | (3ull << 22) | (1ull << 24));
#ifdef EE_TRACE
	{
		char tp[1024];
		snprintf(tp, sizeof(tp), "%s.native", in);
		ee_tracef = fopen(tp, "w");
	}
#endif
	ee_rb = (char*)ram;
	ee_s = &s;
	for(;;)
	{
		int32_t q = slice ? 1 + rand() % slice : 0x3FFFFFFF;
		ee_quota = q;
		s.pc = ee_enter(&s, f, at, kind, &ended);
		count += q + over_given - ee_quota;
		over_given = 0;
		times++;
		if(bails || left_native || ended && s.pc == ret && s.gpr[29].w[0] == sp0) break;
		at = s.pc;
		f = lookup(s.pc, s.pc);
		if(!f) at = 0, f = lookup(s.pc, 0);
		if(!f) break;
	}
	if(getenv("EE_QUOTA")) printf("quota %u, entered %u times, went on %u times\n", count, times, overs);
	fpcr_set(old);
#ifdef EE_TRACE
	fclose(ee_tracef);
	ee_tracef = 0;
#endif
	uint64_t insns = (uint64_t)hx.ihi << 32 | hx.ilo;
	int bad = 0;
	printf("%s: %08X, %llu MIPS instructions in Play!", in, h.func, (unsigned long long)insns);
	if(hw_r || hw_w) printf(", hardware r%u w%u (first %08X)", hw_r, hw_w, hw_first);
	if(left_native) printf(", left native code %u times (first %08X)", left_native, left_at);
	if(bails) printf(", bailed %u times (first %08X)", bails, bail_at);
	printf("\n");
	if(s.pc != ret)
	{
		printf("    returned to %08X instead of %08X\n", s.pc, ret);
		bad++;
	}
	if(getenv("EE_TEMPS"))
	{
		for(int r = 1; r < 28; r++) if(r < 16 || r > 23) s.gpr[r].d[0] = sx.gpr[r].d[0];
		for(int r = 0; r < 20; r++) s.fpr[r] = sx.fpr[r];
		memcpy(s.hi, sx.hi, 32);
		s.fpacc = sx.fpacc, s.fcsr = sx.fcsr;
	}
	for(int r = 1; r < 32; r++)
		if(memcmp(&s.gpr[r], &sx.gpr[r], 16) && !(r == 31 && s.gpr[r].d[0] == ret))
		{
			printf("    r%-2d native %016llX%016llX play %016llX%016llX\n", r, (unsigned long long)s.gpr[r].d[1],
			       (unsigned long long)s.gpr[r].d[0], (unsigned long long)sx.gpr[r].d[1], (unsigned long long)sx.gpr[r].d[0]);
			bad++;
		}
#define CMP(field, n)                                                                       \
	if(memcmp(&s.field, &sx.field, n))                                                      \
	{                                                                                       \
		printf("    " #field " differs\n");                                                \
		bad++;                                                                              \
	}
	CMP(hi, 8) CMP(lo, 8) CMP(hi1, 8) CMP(lo1, 8) CMP(sa, 4) CMP(fpacc, 4);
	for(int r = 0; r < 32; r++)
		if(s.fpr[r] != sx.fpr[r])
		{
			printf("    f%-2d native %08X (%g) play %08X (%g)\n", r, s.fpr[r], ee_f(s.fpr[r]), sx.fpr[r], ee_f(sx.fpr[r]));
			bad++;
		}
	if((s.fcsr ^ sx.fcsr) & 0x800000u)
	{
		printf("    FPU condition differs\n");
		bad++;
	}
	for(int r = 1; r < 32; r++)
		if(memcmp(&s.vf[r], &sx.vf[r], 16))
		{
			printf("    vf%-2d differs\n", r);
			bad++;
		}
	CMP(vacc, 16) CMP(q, 4) CMP(vi, 64);
	sp0 &= RAM_SIZE - 1;
	uint32_t under = sp0 > 0x10000 ? sp0 - 0x10000 : 0;
	memcpy(ram + under, ramx + under, sp0 - under);
	int nr = cmp_words("ram", ram, ramx, RAM_SIZE, 0, ram0);
	int ns = cmp_words("spr", spr, sprx, SPR_SIZE, 0x70000000u, spr0);
	if(nr || ns) printf("    %d RAM and %d SPR words differ\n", nr, ns);
	bad += nr + ns;
	printf("    %s\n", bad ? "MISMATCH" : "ok");
	return bad != 0;
}

int main(int argc, char** argv)
{
	if(getenv("EE_CALLS")) calls_out = fopen(getenv("EE_CALLS"), "w");
	int fails = 0;
	leave_n = getenv("EE_LEAVE") ? atoi(getenv("EE_LEAVE")) : 0;
	for(int k = 1; k < argc; k++) fails += check(argv[k]);
	printf("%d/%d identical\n", argc - 1 - fails, argc - 1);
	return fails != 0;
}

#ifdef EE_SHARE_CHECK
#include <stdio.h>
void ee_share_bad(const char* fn, int line, uint32_t a, const void* h)
{
	static unsigned n;
	if(n++ < 40 || !(n & (n - 1))) fprintf(stderr, "[SHARE] %u: %s line %d: address %08X, host %p\n", n, fn, line, a, h);
}
#endif
