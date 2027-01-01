/* Runtime helpers for VU1 microprograms translated by vu2c.py (C + NEON).
 * Builds for ARMv7 NEON (PS Vita, Cortex-A9) and AArch64 (validation on the Mac). */
#pragma once
#include <arm_neon.h>
#include <stdint.h>

typedef struct vu_state
{
	float32x4_t vf[32];
	float32x4_t acc;
	int32_t vi[16];
	float q, i, p;
	uint32_t mac, clip, status, top, itop;
	uint32_t nkick, pad[3];
	uint32_t kicks[64];
} vu_state;

static const uint32_t VU_MASKS[16][4] __attribute__((aligned(16))) = {
#define L(m) {((m) & 8) ? ~0u : 0u, ((m) & 4) ? ~0u : 0u, ((m) & 2) ? ~0u : 0u, ((m) & 1) ? ~0u : 0u}
    L(0), L(1), L(2), L(3), L(4), L(5), L(6), L(7), L(8), L(9), L(10), L(11), L(12), L(13), L(14), L(15)
#undef L
};
/* compile-time constant masks: built with immediate moves, no memory load */
#define VU_LANE(m, b) (((m) & (b)) ? 0xFFFFFFFFu : 0u)
#define VU_MASK(m) ((uint32x4_t){VU_LANE(m, 8), VU_LANE(m, 4), VU_LANE(m, 2), VU_LANE(m, 1)})
/* Masked write, without the core's registers: a move from NEON to them stops an A9 for a dozen cycles.
 * Halves of the register: its low or high word from a, the other one from b. */
static inline float32x2_t vu_low_of(float32x2_t a, float32x2_t b)
{
	return vreinterpret_f32_u64(vsri_n_u64(vreinterpret_u64_f32(b), vshl_n_u64(vreinterpret_u64_f32(a), 32), 32));
}
static inline float32x2_t vu_high_of(float32x2_t a, float32x2_t b)
{
	return vreinterpret_f32_u64(vsli_n_u64(vreinterpret_u64_f32(b), vshr_n_u64(vreinterpret_u64_f32(a), 32), 32));
}
#define VU_HALF(m, nv, ov) ((m) == 3 ? (nv) : (m) == 0 ? (ov) : (m) == 2 ? vu_low_of((nv), (ov)) : vu_high_of((nv), (ov)))
#ifndef VU_SEL3
#define VU_SEL3 0 /* 1: no mask for three fields either */
#endif
#define VU_SEL(m, nv, ov) \
	((m) == 8 || (m) == 4 || (m) == 2 || (m) == 1 || (m) == 12 || (m) == 3 || (VU_SEL3 && ((m) == 14 || (m) == 13 || (m) == 11 || (m) == 7)) ? \
	 vcombine_f32(VU_HALF((m) >> 2, vget_low_f32(nv), vget_low_f32(ov)), VU_HALF((m) & 3, vget_high_f32(nv), vget_high_f32(ov))) : \
	 vbslq_f32(VU_MASK(m), (nv), (ov)))
/* one field as a float */
#if defined(__arm__)
#define VU_GET_(n, r) \
	static inline float vu_get##n(float32x4_t v) \
	{ \
		register float32x4_t a __asm__("q7") = v; \
		register float f __asm__(r); \
		__asm__("" : "=t"(f) : "w"(a)); \
		return f; \
	}
VU_GET_(0, "s28") VU_GET_(1, "s29") VU_GET_(2, "s30") VU_GET_(3, "s31")
#define VU_GET(v, n) ((n) == 0 ? vu_get0(v) : (n) == 1 ? vu_get1(v) : (n) == 2 ? vu_get2(v) : vu_get3(v))
#else
#define VU_GET(v, n) vgetq_lane_f32((v), (n))
#endif
/* DIV with 1 above: a zero below (denormals are zeros here) gives +/-FLT_MAX, the sign of the zero. The division gives
 * +/-infinity then, brought back without the core's registers. */
static inline float vu_div1(float y)
{
#if defined(__arm__)
	register float f __asm__("s28");
	register float32x2_t d __asm__("d14");
	__asm__("vdiv.f32 %0, %1, %2" : "=t"(f) : "t"(1.0f), "t"(y));
	__asm__("" : "=w"(d) : "t"(f));
	d = vreinterpret_f32_u32(vmin_u32(vreinterpret_u32_s32(vmin_s32(vreinterpret_s32_f32(d), vdup_n_s32(0x7F7FFFFF))), vdup_n_u32(0xFF7FFFFFu)));
	__asm__("" : "=t"(f) : "w"(d));
	return f;
#else
	union { float f; uint32_t u; } x = {y}, r;
	if((x.u & 0x7F800000u) == 0) { r.u = 0x7F7FFFFFu | (x.u & 0x80000000u); return r.f; }
	return 1.0f / y;
#endif
}

#define BCX(v) vdupq_lane_f32(vget_low_f32(v), 0)
#define BCY(v) vdupq_lane_f32(vget_low_f32(v), 1)
#define BCZ(v) vdupq_lane_f32(vget_high_f32(v), 0)
#define BCW(v) vdupq_lane_f32(vget_high_f32(v), 1)

static inline float vu_f(uint32_t bits)
{
	union { uint32_t u; float f; } c;
	c.u = bits;
	return c.f;
}

/* MAC flag: Z (x..w = bits 3..0) and S (bits 7..4), only for written fields. */
static inline uint32_t vu_mac(float32x4_t r, uint32_t fieldmask)
{
	static const uint32_t zw[4] __attribute__((aligned(16))) = {8, 4, 2, 1};
	static const uint32_t sw[4] __attribute__((aligned(16))) = {0x80, 0x40, 0x20, 0x10};
	uint32x4_t z = vandq_u32(vceqq_f32(r, vdupq_n_f32(0.0f)), vld1q_u32(zw));
	uint32x4_t s = vandq_u32(vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(r), 31)), vld1q_u32(sw));
	uint32x4_t f = vorrq_u32(z, s);
	uint32x2_t h = vorr_u32(vget_low_u32(f), vget_high_u32(f));
	return vget_lane_u32(vpadd_u32(h, h), 0) & fieldmask;
}

/* CLIP: shift in 6 judgement bits of fs.xyz against |ft.w|. */
static inline uint32_t vu_clip(uint32_t prev, float32x4_t fs, float32x4_t ft)
{
	static const uint32_t gw[4] __attribute__((aligned(16))) = {1, 4, 16, 0};
	static const uint32_t lw[4] __attribute__((aligned(16))) = {2, 8, 32, 0};
	float32x4_t w = vabsq_f32(BCW(ft));
#if defined(__arm__)
	/* gcc without -funsafe-math-optimizations turns vcgtq_f32 into scalar
	 * VFP compares */
	uint32x4_t gt_, lt_;
	__asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(gt_) : "w"(fs), "w"(w));
	__asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(lt_) : "w"(vnegq_f32(w)), "w"(fs));
	uint32x4_t gt = vandq_u32(gt_, vld1q_u32(gw));
	uint32x4_t lt = vandq_u32(lt_, vld1q_u32(lw));
#else
	uint32x4_t gt = vandq_u32(vcgtq_f32(fs, w), vld1q_u32(gw));
	uint32x4_t lt = vandq_u32(vcltq_f32(fs, vnegq_f32(w)), vld1q_u32(lw));
#endif
	uint32x4_t f = vorrq_u32(gt, lt);
	uint32x2_t h = vorr_u32(vget_low_u32(f), vget_high_u32(f));
	return ((prev << 6) | vget_lane_u32(vpadd_u32(h, h), 0)) & 0xFFFFFF; /* each bit is in one field only */
}

/* VU MAX/MINI compare the raw bits as sign-magnitude integers (works on
 * denormals and integers that games park in VF registers). */
static inline int32x4_t vu_key(float32x4_t a)
{
	int32x4_t i = vreinterpretq_s32_f32(a);
	uint32x4_t neg = vreinterpretq_u32_s32(vshrq_n_s32(i, 31));
	return veorq_s32(i, vreinterpretq_s32_u32(vshrq_n_u32(neg, 1)));
}
static inline float32x4_t vu_max(float32x4_t a, float32x4_t b)
{
	return vbslq_f32(vcgtq_s32(vu_key(a), vu_key(b)), a, b);
}
static inline float32x4_t vu_min(float32x4_t a, float32x4_t b)
{
	return vbslq_f32(vcltq_s32(vu_key(a), vu_key(b)), a, b);
}

/* the same when one of the two is a constant that is not negative: both orders agree then */
#define VU_SMAX(a, b) vreinterpretq_f32_s32(vmaxq_s32(vreinterpretq_s32_f32(a), vreinterpretq_s32_f32(b)))
#define VU_SMIN(a, b) vreinterpretq_f32_s32(vminq_s32(vreinterpretq_s32_f32(a), vreinterpretq_s32_f32(b)))

/* products by one field: a single instruction */
#define VU_HALF_OF(v, n) ((n) < 2 ? vget_low_f32(v) : vget_high_f32(v))
#define VU_MULL(a, v, n) vmulq_lane_f32((a), VU_HALF_OF(v, n), (n) & 1)
#define VU_MLAL(c, a, v, n) vmlaq_lane_f32((c), (a), VU_HALF_OF(v, n), (n) & 1)
#define VU_MLSL(c, a, v, n) vmlsq_lane_f32((c), (a), VU_HALF_OF(v, n), (n) & 1)

/* MAC flag when only the S bits are read */
static inline uint32_t vu_mac_s(float32x4_t r, uint32_t fieldmask)
{
	static const uint32_t sw[4] __attribute__((aligned(16))) = {0x80, 0x40, 0x20, 0x10};
	uint32x2_t h;
	if(fieldmask == 0x88) return vget_lane_u32(vreinterpret_u32_f32(vget_low_f32(r)), 0) >> 31 << 7;
	uint32x4_t s = vandq_u32(vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(r), 31)), vld1q_u32(sw));
	h = vorr_u32(vget_low_u32(s), vget_high_u32(s));
	return vget_lane_u32(vpadd_u32(h, h), 0) & fieldmask;
}

/* a vector whose vu_mac is this */
static inline float32x4_t vu_unmac(uint32_t mac)
{
	uint32_t v[4];
	for(int i = 0; i < 4; i++) v[i] = ((mac >> (7 - i) & 1) << 31) | ((mac >> (3 - i) & 1) ? 0 : 0x3F800000u);
	return vreinterpretq_f32_u32(vld1q_u32(v));
}

/* fast loops: p is known to stay inside the memory */
#define VU_LOAD(p) (*(const float32x4_t*)(p))
#define VU_LOAD16(p) (*(const int16_t*)(p))
#define VU_STORE(p, v) (*(float32x4_t*)(p) = (v))

#define VU_LQ(mem, a) vld1q_f32((const float*)((mem) + (((a) & 0x3FF) << 2)))
#define VU_PTR(mem, a) ((float*)((mem) + (((a) & 0x3FF) << 2)))

#ifndef VU_TRACE
#define VU_TRACE(pc) ((void)0)
#endif
#ifndef VU_NOTE_ST
#define VU_NOTE_ST(pc, a) ((void)0)
#endif

void vu_prog(vu_state* s, uint32_t* mem, uint32_t entry);

#ifdef VU_HOST_KICK
void VU_HOST_KICK(vu_state* s, uint32_t* mem, uint32_t addr);
#define VU_KICK(s, a) VU_HOST_KICK((s), mem, (a))
#ifdef VU_AUTO
/* a computed jump to a place that is not translated: the JIT goes on from there */
#define VU2C_JR_MISS(x) (s->pad[2] = (x) | 1)
#endif
#else
#define VU_KICK(s, a) ((s)->kicks[(s)->nkick++ & 63] = (a))
#endif
#if defined(VU_PRECISE) && defined(__arm__)
/* NEON can only round to nearest; the VFP, one number at a time, rounds toward zero like the
 * PS2 (FPSCR is set so in this thread). For the small programs that place copies of textures:
 * a coordinate off by one bit takes the wrong texel. */
#include "../../eerecomp/vfp4.h"
#define VU_LANES(name, op) static inline __attribute__((always_inline)) float32x4_t name(float32x4_t a, float32x4_t b) { float32x4_t r; EE_ANY(r); EE_SM(op, r, a, b, 15, -1); return r; }
VU_LANES(vu_addz, "vadd.f32")
VU_LANES(vu_subz, "vsub.f32")
VU_LANES(vu_mulz, "vmul.f32")
#define vaddq_f32 vu_addz
#define vsubq_f32 vu_subz
#define vmulq_f32 vu_mulz
#define vmlaq_f32(c, a, b) vu_addz(c, vu_mulz(a, b))
#define vmlsq_f32(c, a, b) vu_subz(c, vu_mulz(a, b))
#undef VU_MULL
#undef VU_MLAL
#undef VU_MLSL
#define VU_MULL(a, v, n) vu_mulz(a, vdupq_lane_f32(VU_HALF_OF(v, n), (n) & 1))
#define VU_MLAL(c, a, v, n) vu_addz(c, vu_mulz(a, vdupq_lane_f32(VU_HALF_OF(v, n), (n) & 1)))
#define VU_MLSL(c, a, v, n) vu_subz(c, vu_mulz(a, vdupq_lane_f32(VU_HALF_OF(v, n), (n) & 1)))
#endif
