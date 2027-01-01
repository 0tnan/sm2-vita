/* Runtime support for EE code translated to C by ee2c.py.
 *
 * ee_state has the layout of Play!'s MIPSSTATE (Source/MIPS.h) up to the VU0
 * integer registers, so translated code can run on Play!'s own state.
 * Memory out of RAM goes through ee_tab: one entry per 4 KB guest page holding
 * (host page - guest page), or 0 for pages that need the slow path
 * (hardware registers, unmapped).
 *
 * FPU semantics follow Play!: operands clamped (exponent 255 -> +-FLT_MAX),
 * host rounding toward zero with denormals flushed (set by the caller),
 * division by zero -> +-FLT_MAX, rsqrt = fs * (1 / sqrt(ft)). */
#ifndef EE_RT_H
#define EE_RT_H
#include <stdint.h>
#include <string.h>
#include <math.h>

/* the generated functions are huge: gcc's inlining limits would turn these
 * small helpers into calls */
#define EE_INLINE static inline __attribute__((always_inline))

typedef union
{
	uint64_t d[2];
	int64_t sd[2];
	uint32_t w[4];
	int32_t sw[4];
	uint16_t h[8];
	int16_t sh[8];
	uint8_t b[16];
	int8_t sb[16];
	float f[4];
} __attribute__((aligned(16))) ee_q;

typedef struct ee_state
{
	uint32_t pc;        /* nPC */
	uint32_t delayed;   /* nDelayedJumpAddr */
	uint32_t exception; /* nHasException */
	int32_t quota;      /* cycleQuota */
	ee_q gpr[32];
	uint32_t hi[2], lo[2], hi1[2], lo1[2];
	uint32_t sa;
	uint32_t cop0[32];
	uint32_t pccr, pcr[2];
	uint32_t fpr[32];   /* nCOP1 */
	uint32_t fpacc;     /* nCOP1A */
	uint32_t fcsr;      /* nFCSR: C flag in bit 23 */
	ee_q vf[33];        /* nCOP2 */
	ee_q vacc;          /* nCOP2A */
	ee_q vf_preup, vf_upres;
	uint32_t q, i, p, r, cf, mf, sf, df, t;
	uint32_t vi[16];
} ee_state;

/* A translated function. x, y, z: those of a0, a1, a2 that it takes from there and not from ee_state (EE_ARGS in its
 * kind: conventions() in ee2c.py), without gaps; they are always sign-extended 32-bit numbers. It gives v0 back if its
 * kind says EE_GIVES (then v0 is not in ee_state), nothing otherwise.
 * The return address is only in ee_state.gpr[31] for the few functions that read it (ee2c.py: WANTS_RA) */
typedef uint32_t (*ee_fn)(uint32_t x, uint32_t y, uint32_t z);
struct ee_entry
{
	uint32_t addr;
	ee_fn fn;
	uint32_t at, kind;
};
enum
{
	EE_PRIVATE = 1, /* only called by its name. The others take a0 in the register, and only it */
	EE_GIVES = 2,
	EE_ARGS = 4, /* a0, 8: a1, 16: a2 */
};

/* The state of the processor and what is left of the time slice: in two registers of the Vita build (-ffixed-r6
 * -ffixed-r8), for all translated code. ee_state.pc and .quota are only for the host, at both ends. */
#if defined(EE_RAM_REG)
register ee_state* ee_s __asm__("r6");
register int32_t ee_quota __asm__("r8");
#else
extern ee_state* ee_s;
extern int32_t ee_quota;
#endif
/* ee_quota under this is not a number of instructions. After a call: the function has left, the emulator goes on at
 * ee_at; the caller leaves too, with a note of what it had in its registers (struct ee_left below). At the start of a
 * function: it has to go on from ee_at, with everything in ee_state. The number itself is in ee_rest. */
#define EE_OUT (-0x20000000)
extern uint32_t ee_at;
extern int32_t ee_rest;
void ee_go(uint32_t pc); /* the emulator goes on at pc */
/* The time slice is over at the head of a loop (owed: instructions not counted yet). 0: the emulator did what it had to
 * and gave another one, the loop goes on. Otherwise the function leaves. On the Vita all the registers are kept: for the
 * code around this is not a call. */
#if defined(EE_RAM_REG)
EE_INLINE int ee_over(int32_t owed)
{
	register int32_t r __asm__("r0") = owed;
	__asm__ volatile("bl ee_over_all" : "+r"(r), "+r"(ee_quota)::"ip", "lr", "cc", "vfpcc", "memory");
	return r;
}
#else
int ee_over(int32_t owed);
#endif
/* syscall or ei at pc, everything that it reads is in ee_state. 0: done, the code goes on after it. Otherwise the place
 * where the emulator goes on */
uint32_t ee_ask(uint32_t pc, int ei);

/* s0-s7, fp, ra; f20-f31 */
struct ee_regs
{
	uint64_t r[10];
	uint32_t f[12];
};
/* where a function keeps what it has to give back, at some place of its code; bits: in the order of ee_regs */
struct ee_frame
{
	uint32_t saved; /* its frame has room for the value of its caller */
	uint32_t both;  /* and the register has it again as well */
	int32_t size;   /* from sp to its value at the entry */
	int16_t off[];  /* the places, from sp at the entry */
};
/* a function on the way out */
struct ee_left
{
	const struct ee_frame* d;
	uint32_t live; /* the registers whose value it still needs */
	struct ee_regs v;
};
extern struct ee_left* ee_lefts;
extern const struct ee_frame ee_no_frame;
void ee_back(const struct ee_frame* d);
int ee_leave_now(void); /* ee2c.py --leave */

/* block trace hook (eecheck -DEE_BLK(a)=ee_blk(a)): one call per block entered */
/* a local read as 64-bit is not a sign-extended 32-bit value */
#define EE_NSX(r) ((uint64_t)(r) != (uint64_t)(int64_t)(int32_t)(r))
/* leave native code at pc: the emulator runs on from there */
void ee_bail(uint32_t pc);
#ifndef EE_BLK
#define EE_BLK(a) ((void)0)
#else
void ee_blk(uint32_t a);
#endif

/* registers whose value nobody reads any more at a call or a return (eelive.py): they are not stored. -DEE_POISON
   writes rubbish in them, and nothing must change (g, f: masks; x: hi lo hi1 lo1 facc fcc) */
#ifdef EE_POISON
void ee_dead(ee_state* s, uint32_t g, uint32_t f, uint32_t x);
#define EE_DEAD(g, f, x) ee_dead(ee_s, g, f, x)
#else
#define EE_DEAD(g, f, x) ((void)0)
#endif

/* the registers of the mask are known to hold a sign-extended 32-bit number (eenarrow.py); -DEE_NAR_CHECK looks */
#ifdef EE_NAR_CHECK
void ee_nar(ee_state* s, uint32_t mask, uint32_t pc);
#define EE_NAR(mask, pc) ee_nar(ee_s, mask, pc)
#else
#define EE_NAR(mask, pc) ((void)0)
#endif

extern uintptr_t ee_tab[1 << 20];

/* slow paths and services (ee_runtime.c, or the Play! glue) */
uint32_t ee_slow_r8(ee_state* s, uint32_t a);
uint32_t ee_slow_r16(ee_state* s, uint32_t a);
uint32_t ee_slow_r32(ee_state* s, uint32_t a);
uint64_t ee_slow_r64(ee_state* s, uint32_t a);
void ee_slow_r128(ee_state* s, uint32_t a, ee_q* v);
void ee_slow_w8(ee_state* s, uint32_t a, uint32_t v);
void ee_slow_w16(ee_state* s, uint32_t a, uint32_t v);
void ee_slow_w32(ee_state* s, uint32_t a, uint32_t v);
void ee_slow_w64(ee_state* s, uint32_t a, uint64_t v);
void ee_slow_w128(ee_state* s, uint32_t a, const ee_q* v);
/* indirect calls. ee_dir: one slot per word of .text (and a few more, for a bound that one ARM instruction can hold),
 * the function that starts there if anybody can call it, else ee_other, which looks further. The jump is made on the
 * spot and not in a common function: the processor guesses the target of each from the last time. Anything that is not
 * the address of an instruction ends in the last slot. */
#define EE_DIR_N ((EE_TEXT_HI - EE_TEXT_LO + 0x7FFFu & ~0x7FFFu) >> 2)
typedef void (*ee_pub)(uint32_t a0, uint32_t target);
#if defined(EE_RAM_REG) && defined(EE_TEXT_LO)
extern ee_pub ee_dir[EE_DIR_N + 1];
EE_INLINE void ee_call(uint32_t a0, uint32_t target)
{
	uint32_t i = target - EE_TEXT_LO;
	i = i >> 2 | i << 30;
	if(i > EE_DIR_N) i = EE_DIR_N;
	ee_dir[i](a0, target);
}
#else
void ee_call(uint32_t a0, uint32_t target);
#endif
uint32_t ee_mfc0(ee_state* s, int reg);
void ee_mtc0(ee_state* s, int reg, uint32_t v);
void ee_bad_resume(void);
void ee_vcallms(ee_state* s, uint32_t entry);    /* a program of VU0, from start to end */

/* ---- memory -------------------------------------------------------- */
/* Nearly nine accesses out of ten are in RAM: a plain comparison, and the address of the RAM in the host. The others
 * (scratchpad, mirrors, hardware) go through the page table, out of line (ee_far.h).
 * Vita build: the address of the RAM lives in r9 for all translated code (built with -ffixed-r9; the glue sets r9
 * before entering native code, other code keeps it as a callee-saved register) */
#define EE_RAM_END 0x2000000u
#if defined(EE_RAM_REG)
register char* ee_rb __asm__("r9");
#else
extern char* ee_rb;
#endif
#define EE_IN_RAM(a) __builtin_expect((uint32_t)(a) < EE_RAM_END, 1)
#define EE_PAGE(a) (ee_tab[(uint32_t)(a) >> 12])
uint32_t ee_far_r8(uint32_t a);
uint32_t ee_far_r16(uint32_t a);
uint32_t ee_far_r32(uint32_t a);
uint64_t ee_far_r64(uint32_t a);
void ee_far_r128(uint32_t a, ee_q* v);
void ee_far_w8(uint32_t a, uint32_t v);
void ee_far_w16(uint32_t a, uint32_t v);
void ee_far_w32(uint32_t a, uint32_t v);
void ee_far_w64(uint32_t a, uint64_t v);
void ee_far_w128(uint32_t a, const ee_q* v);
typedef uint16_t __attribute__((may_alias)) ee_u16a;
typedef uint32_t __attribute__((may_alias)) ee_u32a;
typedef uint64_t __attribute__((may_alias)) ee_u64a;
typedef uint32_t __attribute__((may_alias, aligned(1))) ee_u32u;
typedef uint64_t __attribute__((may_alias, aligned(1))) ee_u64u;

EE_INLINE uint32_t ee_lbu(ee_state* s, uint32_t a)
{
	return EE_IN_RAM(a) ? *(const uint8_t*)(ee_rb + a) : ee_far_r8(a);
}
EE_INLINE uint32_t ee_lhu(ee_state* s, uint32_t a)
{
	return EE_IN_RAM(a) ? *(const ee_u16a*)(ee_rb + a) : ee_far_r16(a);
}
EE_INLINE uint32_t ee_lw(ee_state* s, uint32_t a)
{
	return EE_IN_RAM(a) ? *(const ee_u32a*)(ee_rb + a) : ee_far_r32(a);
}
EE_INLINE uint64_t ee_ld(ee_state* s, uint32_t a)
{
	return EE_IN_RAM(a) ? *(const ee_u64a*)(ee_rb + a) : ee_far_r64(a);
}
EE_INLINE void ee_lq(ee_state* s, uint32_t a, ee_q* v)
{
	a &= ~15u;
	if(EE_IN_RAM(a))
		memcpy(v, ee_rb + a, 16);
	else
		ee_far_r128(a, v);
}
EE_INLINE void ee_sb(ee_state* s, uint32_t a, uint32_t v)
{
	if(EE_IN_RAM(a))
		*(uint8_t*)(ee_rb + a) = (uint8_t)v;
	else
		ee_far_w8(a, v);
}
EE_INLINE void ee_sh(ee_state* s, uint32_t a, uint32_t v)
{
	if(EE_IN_RAM(a))
		*(ee_u16a*)(ee_rb + a) = (uint16_t)v;
	else
		ee_far_w16(a, v);
}
EE_INLINE void ee_sw(ee_state* s, uint32_t a, uint32_t v)
{
	if(EE_IN_RAM(a))
		*(ee_u32a*)(ee_rb + a) = v;
	else
		ee_far_w32(a, v);
}
EE_INLINE void ee_sd(ee_state* s, uint32_t a, uint64_t v)
{
	if(EE_IN_RAM(a))
		*(ee_u64a*)(ee_rb + a) = v;
	else
		ee_far_w64(a, v);
}
EE_INLINE void ee_sq(ee_state* s, uint32_t a, const ee_q* v)
{
	a &= ~15u;
	if(EE_IN_RAM(a))
		memcpy(ee_rb + a, v, 16);
	else
		ee_far_w128(a, v);
}

/* the same through a host address: h<n> of a guest pointer r<n> already looked
 * up (EE_H; EE_HA: known to be aligned on 16 bytes), or a known address in RAM (EE_R) */
/* the stack is always in RAM: the program never puts it anywhere else (the host checks where it enters) */
#define ee_hsp(r) (ee_rb + (uint32_t)(r))
#ifdef EE_SHARE_CHECK /* each of them against the page table */
void ee_share_bad(const char* fn, int line, uint32_t a, const void* h);
#define EE_HC(h, a, m) (__extension__({ char* h_ = (h); uint32_t a_ = (a); uintptr_t p_ = EE_PAGE(a_); \
	if(!p_ || (char*)(p_ + a_) != h_ || (a_ & (m))) ee_share_bad(__func__, __LINE__, a_, h_); h_; }))
#define EE_H(h, o, a) EE_HC((h) + (o), a, 0)
#define EE_HA(h, o, a) EE_HC((h) + (o), a, 15)
#define EE_R(a) EE_HC(ee_rb + (a), a, 0)
#else
#define EE_H(h, o, a) ((h) + (o))
#define EE_HA(h, o, a) ((char*)__builtin_assume_aligned((h) + (o), 16))
#define EE_R(a) (ee_rb + (a))
#endif
typedef float __attribute__((may_alias)) ee_f32a;
EE_INLINE uint32_t ee_hlbu(const char* p) { return *(const uint8_t*)p; }
EE_INLINE uint32_t ee_hlhu(const char* p) { return *(const ee_u16a*)p; }
EE_INLINE uint32_t ee_hlw(const char* p) { return *(const ee_u32a*)p; }
EE_INLINE float ee_hlf(const char* p) { return *(const ee_f32a*)p; }
EE_INLINE uint64_t ee_hld(const char* p) { return *(const ee_u64a*)p; }
EE_INLINE uint32_t ee_hulw(const char* p) { return *(const ee_u32u*)p; }
EE_INLINE uint64_t ee_huld(const char* p) { return *(const ee_u64u*)p; }
EE_INLINE void ee_hlq(const char* p, ee_q* v) { memcpy(v, (const void*)((uintptr_t)p & ~(uintptr_t)15), 16); }
EE_INLINE void ee_hsb(char* p, uint32_t v) { *(uint8_t*)p = (uint8_t)v; }
EE_INLINE void ee_hsh(char* p, uint32_t v) { *(ee_u16a*)p = (uint16_t)v; }
EE_INLINE void ee_hsw(char* p, uint32_t v) { *(ee_u32a*)p = v; }
EE_INLINE void ee_hsf(char* p, float v) { *(ee_f32a*)p = v; }
EE_INLINE void ee_hsd(char* p, uint64_t v) { *(ee_u64a*)p = v; }
EE_INLINE void ee_husw(char* p, uint32_t v) { *(ee_u32u*)p = v; }
EE_INLINE void ee_husd(char* p, uint64_t v) { *(ee_u64u*)p = v; }
EE_INLINE void ee_hsq(char* p, const ee_q* v) { memcpy((void*)((uintptr_t)p & ~(uintptr_t)15), v, 16); }

/* unaligned pairs, little endian: Play!'s LWL_Proxy... (MA_MIPSIV.cpp);
 * LWL/LWR results are sign-extended from 32 bits */
static const uint32_t ee_lwmr[4] = {0x00FFFFFF, 0x0000FFFF, 0x000000FF, 0x00000000};
static const uint32_t ee_lwml[4] = {0xFFFFFF00, 0xFFFF0000, 0xFF000000, 0x00000000};
static const uint64_t ee_ldmr[8] = {0x00FFFFFFFFFFFFFFull, 0x0000FFFFFFFFFFFFull, 0x000000FFFFFFFFFFull,
                                    0x00000000FFFFFFFFull, 0x0000000000FFFFFFull, 0x000000000000FFFFull,
                                    0x00000000000000FFull, 0};
static const uint64_t ee_ldml[8] = {0xFFFFFFFFFFFFFF00ull, 0xFFFFFFFFFFFF0000ull, 0xFFFFFFFFFF000000ull,
                                    0xFFFFFFFF00000000ull, 0xFFFFFF0000000000ull, 0xFFFF000000000000ull,
                                    0xFF00000000000000ull, 0};
EE_INLINE int64_t ee_lwl(ee_state* s, uint32_t a, int64_t rt)
{
	uint32_t o = a & 3, m = ee_lw(s, a & ~3u) << ((3 - o) * 8);
	return (int32_t)(((uint32_t)rt & ee_lwmr[o]) | m);
}
EE_INLINE int64_t ee_lwr(ee_state* s, uint32_t a, int64_t rt)
{
	uint32_t o = a & 3, m = ee_lw(s, a & ~3u) >> (o * 8);
	return (int32_t)(((uint32_t)rt & ee_lwml[3 - o]) | m);
}
EE_INLINE void ee_swl(ee_state* s, uint32_t a, int64_t rt)
{
	uint32_t o = a & 3, m = ee_lw(s, a & ~3u) & ee_lwml[o];
	ee_sw(s, a & ~3u, m | ((uint32_t)rt >> ((3 - o) * 8)));
}
EE_INLINE void ee_swr(ee_state* s, uint32_t a, int64_t rt)
{
	uint32_t o = a & 3, m = ee_lw(s, a & ~3u) & ee_lwmr[3 - o];
	ee_sw(s, a & ~3u, m | ((uint32_t)rt << (o * 8)));
}
EE_INLINE int64_t ee_ldl(ee_state* s, uint32_t a, int64_t rt)
{
	uint32_t o = a & 7;
	uint64_t m = ee_ld(s, a & ~7u) << ((7 - o) * 8);
	return (int64_t)(((uint64_t)rt & ee_ldmr[o]) | m);
}
EE_INLINE int64_t ee_ldr(ee_state* s, uint32_t a, int64_t rt)
{
	uint32_t o = a & 7;
	uint64_t m = ee_ld(s, a & ~7u) >> (o * 8);
	return (int64_t)(((uint64_t)rt & ee_ldml[7 - o]) | m);
}
EE_INLINE void ee_sdl(ee_state* s, uint32_t a, int64_t rt)
{
	uint32_t o = a & 7;
	uint64_t m = ee_ld(s, a & ~7u) & ee_ldml[o];
	ee_sd(s, a & ~7u, m | ((uint64_t)rt >> ((7 - o) * 8)));
}
EE_INLINE void ee_sdr(ee_state* s, uint32_t a, int64_t rt)
{
	uint32_t o = a & 7;
	uint64_t m = ee_ld(s, a & ~7u) & ee_ldmr[7 - o];
	ee_sd(s, a & ~7u, m | ((uint64_t)rt << (o * 8)));
}
/* lwl/lwr (ldl/ldr, swl/swr, sdl/sdr) pairs on the same register: one
 * unaligned access (Cortex-A9 and arm64 do them in normal memory); across a
 * page or off RAM, the two partial accesses */
EE_INLINE uint32_t ee_ulw(ee_state* s, uint32_t a)
{
	if(__builtin_expect(a <= EE_RAM_END - 4, 1)) return *(const ee_u32u*)(ee_rb + a);
	return (uint32_t)ee_lwl(s, a + 3, ee_lwr(s, a, 0));
}
EE_INLINE uint64_t ee_uld(ee_state* s, uint32_t a)
{
	if(__builtin_expect(a <= EE_RAM_END - 8, 1)) return *(const ee_u64u*)(ee_rb + a);
	return (uint64_t)ee_ldl(s, a + 7, ee_ldr(s, a, 0));
}
EE_INLINE void ee_usw(ee_state* s, uint32_t a, uint32_t v)
{
	if(__builtin_expect(a <= EE_RAM_END - 4, 1)) { *(ee_u32u*)(ee_rb + a) = v; return; }
	ee_swl(s, a + 3, (int32_t)v);
	ee_swr(s, a, (int32_t)v);
}
EE_INLINE void ee_usd(ee_state* s, uint32_t a, uint64_t v)
{
	if(__builtin_expect(a <= EE_RAM_END - 8, 1)) { *(ee_u64u*)(ee_rb + a) = v; return; }
	ee_sdl(s, a + 7, (int64_t)v);
	ee_sdr(s, a, (int64_t)v);
}

/* ---- FPU (single precision, Play! semantics) ------------------------- */
EE_INLINE float ee_f(uint32_t b)
{
	float f;
	memcpy(&f, &b, 4);
	return f;
}
EE_INLINE uint32_t ee_b(float f)
{
	uint32_t b;
	memcpy(&b, &f, 4);
	return b;
}
#ifndef EE_NO_CLAMP
/* Play!'s FP_ClampS: smin with 0x7F7FFFFF, then umin with 0xFF7FFFFF. The Vita has these two as they are, on the
 * registers where the number already is: two short instructions instead of seven, and nothing to be waited for */
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
#if defined(__arm__) && defined(__ARM_NEON) && !defined(EE_PLAIN) /* EE_PLAIN: one number after the other, for opstest.py */
#if defined(EE_RAM_REG)
/* two registers of the Vita build keep the bounds (as r9 keeps the RAM: -ffixed-s28 to s31) */
register int32x2_t ee_hi2 __asm__("d14");
register uint32x2_t ee_lo2 __asm__("d15");
#define EE_CL_SET() (ee_hi2 = vdup_n_s32(0x7F7FFFFF), ee_lo2 = vdup_n_u32(0xFF7FFFFFu))
#else
#define ee_hi2 vdup_n_s32(0x7F7FFFFF)
#define ee_lo2 vdup_n_u32(0xFF7FFFFFu)
#endif
#define EE_CLQ_HI vdupq_lane_s32(ee_hi2, 0)
#define EE_CLQ_LO vmvnq_u32(vdupq_n_u32(0x00800000u))
EE_INLINE float ee_cl(float f)
{
	int32x2_t v = vmin_s32(vreinterpret_s32_f32(vdup_n_f32(f)), ee_hi2);
	return vget_lane_f32(vreinterpret_f32_u32(vmin_u32(vreinterpret_u32_s32(v), ee_lo2)), 0);
}
#else
#define EE_CLQ_HI vdupq_n_s32(0x7F7FFFFF)
#define EE_CLQ_LO vdupq_n_u32(0xFF7FFFFFu)
EE_INLINE float ee_cl(float f)
{
	int32_t b = (int32_t)ee_b(f);
	if(b > 0x7F7FFFFF) b = 0x7F7FFFFF;
	if((uint32_t)b > 0xFF7FFFFFu) b = (int32_t)0xFF7FFFFFu;
	return ee_f((uint32_t)b);
}
#endif
#else
#define ee_cl(f) (f)
#endif
EE_INLINE float ee_fdiv(float fs, float ft)
{
	if(!(ee_b(ft) & 0x7F800000u)) return ee_f(0x7F7FFFFFu | ((ee_b(fs) ^ ee_b(ft)) & 0x80000000u));
	return ee_cl(fs) / ee_cl(ft);
}
EE_INLINE float ee_frsqrt(float fs, float ft)
{
	if(!(ee_b(ft) & 0x7F800000u)) return ee_f(0x7F7FFFFFu | ((ee_b(fs) ^ ee_b(ft)) & 0x80000000u));
	return ee_cl(fs) * (1.0f / __builtin_sqrtf(ee_cl(ft)));
}
EE_INLINE float ee_fsqrt(float ft)
{
	return __builtin_sqrtf(__builtin_fabsf(ee_cl(ft)));
}
/* cvt.w.s: the whole number, as the bits of a float register */
#if defined(__arm__) && !defined(EE_PLAIN)
EE_INLINE float ee_cvtwf(float f)
{
	float w; /* vcvt: toward zero, saturates, 0 for a NaN */
	__asm__("vcvt.s32.f32 %0, %1" : "=t"(w) : "t"(f));
	return w;
}
#else
#define ee_cvtwf(f) ee_f((uint32_t)ee_cvtw(f))
#endif
EE_INLINE int32_t ee_cvtw(float f)
{
	/* saturating truncation, like ARM vcvt / fcvtzs */
	if(f >= 2147483648.0f) return 0x7FFFFFFF;
	if(f <= -2147483648.0f) return (int32_t)0x80000000u;
	if(f != f) return 0;
	return (int32_t)f;
}
/* Play! uses ARM64 FMAX/FMIN on clamped operands (no NaN left): the larger
 * value, +0 above -0 (equal values: AND / OR of the bits) */
EE_INLINE float ee_fmax(float a, float b)
{
	a = ee_cl(a), b = ee_cl(b);
	if(a == b) return ee_f(ee_b(a) & ee_b(b));
	return a > b ? a : b;
}
EE_INLINE float ee_fmin(float a, float b)
{
	a = ee_cl(a), b = ee_cl(b);
	if(a == b) return ee_f(ee_b(a) | ee_b(b));
	return a < b ? a : b;
}

/* ---- integer helpers ------------------------------------------------- */
EE_INLINE void ee_div(int64_t rs, int64_t rt, int64_t* lo, int64_t* hi)
{
	int32_t a = (int32_t)rs, b = (int32_t)rt;
	if(b == 0)
	{
		*lo = a < 0 ? 1 : -1;
		*hi = a;
	}
	else if(a == (int32_t)0x80000000 && b == -1)
	{
		*lo = (int32_t)0x80000000;
		*hi = 0;
	}
	else
	{
		*lo = a / b;
		*hi = a % b;
	}
}
EE_INLINE void ee_divu(int64_t rs, int64_t rt, int64_t* lo, int64_t* hi)
{
	uint32_t a = (uint32_t)rs, b = (uint32_t)rt;
	if(b == 0)
	{
		*lo = -1;
		*hi = (int32_t)a;
	}
	else
	{
		*lo = (int32_t)(a / b);
		*hi = (int32_t)(a % b);
	}
}
#endif
