/* Minimal runtime for running translated EE code in the A9 model (a9ee.py):
 * no Play! behind it. Hardware accesses are counted and read as 0; a call or
 * jump to code that is not translated stops native execution (s->pc = target).
 * a9ee.py fills ee_tab and the state, then starts a9_run(state, function). */
#include "ee_funcs.h"

extern const struct ee_entry ee_entries[];
extern const unsigned ee_nentries;

/* page table (filled by a9ee.py) right before the state */
struct a9_mem
{
	uintptr_t tab[1 << 20];
	ee_state st;
} a9_mem __attribute__((aligned(16)));
extern uintptr_t ee_tab[1 << 20] __attribute__((alias("a9_mem")));
#include "ee_far.h"
#include "ee_left.h"
volatile uint32_t a9_hw, a9_left, a9_left_at, a9_bad;

static void hw(void) { a9_hw++; }
void ee_vcallms(ee_state* s, uint32_t entry) { (void)s; (void)entry; hw(); }
uint32_t ee_slow_r8(ee_state* s, uint32_t a) { (void)s; (void)a; hw(); return 0; }
uint32_t ee_slow_r16(ee_state* s, uint32_t a) { (void)s; (void)a; hw(); return 0; }
uint32_t ee_slow_r32(ee_state* s, uint32_t a) { (void)s; (void)a; hw(); return 0; }
uint64_t ee_slow_r64(ee_state* s, uint32_t a) { (void)s; (void)a; hw(); return 0; }
void ee_slow_r128(ee_state* s, uint32_t a, ee_q* v) { (void)s; (void)a; hw(); v->d[0] = v->d[1] = 0; }
void ee_slow_w8(ee_state* s, uint32_t a, uint32_t v) { (void)s; (void)a; (void)v; hw(); }
void ee_slow_w16(ee_state* s, uint32_t a, uint32_t v) { (void)s; (void)a; (void)v; hw(); }
void ee_slow_w32(ee_state* s, uint32_t a, uint32_t v) { (void)s; (void)a; (void)v; hw(); }
void ee_slow_w64(ee_state* s, uint32_t a, uint64_t v) { (void)s; (void)a; (void)v; hw(); }
void ee_slow_w128(ee_state* s, uint32_t a, const ee_q* v) { (void)s; (void)a; (void)v; hw(); }
uint32_t ee_mfc0(ee_state* s, int reg) { return s->cop0[reg]; }
void ee_mtc0(ee_state* s, int reg, uint32_t v) { s->cop0[reg] = v; }
volatile uint32_t a9_bails;
void ee_bail(uint32_t pc)
{
	a9_bails++;
	ee_go(pc);
}
void ee_bad_resume(void)
{
	a9_bad++;
	ee_go(ee_at);
}

/* direct table: one slot per word of .text, filled by a9ee.py from the
 * symbol table (the Play! glue would build it from ee_entries), and the kind
 * of the function to start with */
uint32_t a9_kind;
ee_pub ee_dir[EE_DIR_N + 1];
void ee_other(uint32_t a0, uint32_t t);

static inline ee_fn lookup(uint32_t a)
{
	uint32_t i = (a - EE_TEXT_LO) >> 2;
	return i < EE_DIR_N && !(a & 3) && ee_dir[i] != ee_other ? (ee_fn)ee_dir[i] : 0;
}

void ee_other(uint32_t a0, uint32_t t)
{
	ee_s->gpr[4].sd[0] = (int32_t)a0;
	if(!a9_left++) a9_left_at = t;
	ee_go(t);
}

ee_fn a9_find(uint32_t a) { return lookup(a); }

/* no libc in the A9 model (build this file with -fno-tree-loop-distribute-patterns) */
void* memcpy(void* d, const void* s, __SIZE_TYPE__ n)
{
	uint8_t* a = d;
	const uint8_t* b = s;
	if(!(((uintptr_t)a | (uintptr_t)b | n) & 3))
	{
		uint32_t* aw = d;
		const uint32_t* bw = s;
		for(n >>= 2; n; n--) *aw++ = *bw++;
		return d;
	}
	while(n--) *a++ = *b++;
	return d;
}
void* memset(void* d, int c, __SIZE_TYPE__ n)
{
	uint8_t* a = d;
	while(n--) *a++ = (uint8_t)c;
	return d;
}

void __attribute__((naked, used)) ee_over_all(void) { __asm__("mov r0, #1\nbx lr"); }

uint32_t ee_ask(uint32_t pc, int ei) { return pc; }
void ee_list_wait(int on) { (void)on; }
void ee_list_end(void) {}
void ee_list_free(uint32_t address) { (void)address; }
void ee_main_step(void) {}
void ee_map_points(int on) { (void)on; }
void ee_rope(int on, float radius) { (void)on, (void)radius; }
int ee_anim_known(uint32_t clip, uint32_t src, uint32_t dest, uint32_t frames) { (void)clip, (void)src, (void)dest, (void)frames; return 0; }
void ee_anim_done(void) {}

void a9_run(ee_state* s, uint32_t func)
{
	ee_rb = (char*)ee_tab[0];
	EE_CL_SET();
	ee_fn f = lookup(func);
	if(!f) return;
	int ended;
	ee_s = s;
	ee_quota = s->quota;
	s->pc = ee_enter(s, f, 0, a9_kind, &ended);
	s->quota = ee_quota;
}
