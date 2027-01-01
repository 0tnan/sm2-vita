/* The main loop (0x1b48..0x1c78) of the programs that draw the people in the streets: 0x1720 and 0x17a0. Written by hand, two
 * vertices at a time: in translated C a vertex took about 145 instructions, a third of them to move registers around, and
 * waited for its clip flags to come back to the core. Everything else of these programs is translated (vuauto.py); vu1gen.py
 * puts the call where the translated loop has checked that no address goes round.
 *
 * A vertex, at A = vi07 (3 qwords), with its bone (4 rows) at the address that vi09 points to:
 *   n = A[1] * I - 1, p = A[2] * vf18.w, uv = A[0] * vf19.w; turned by the bone
 *   light = vf08..10 * n, not under 0; colour = vf11..14 * light + vf15, from 0 to 255
 *   c = vf04..07 * p; s = vf03 * c.w + vf02 * c; q = 1 / s.w
 *   out: A[0] = ((uv + vf16) q, q, s.w)   A[1] = colour (w: vf17's)   A[2] = s q in 12.4, w |= 0x8008 if this vertex or one
 *   of the two before is out of the volume
 * The microcode ends a vertex up to three turns after it started it: what is still to come when the loop is entered is
 * done first, and the registers are left as after a whole turn. The operations are the same, in the same order: same bits. */
#pragma once
#include "vu_rt.h"

typedef struct
{
	float32x4_t col3, col2, col1; /* vf17, vf22, vf18: colours of the three vertices before, less and less finished */
	float32x4_t s, uv;            /* vf21, vf19: the one before, to be divided */
	float q, q_before;
	int32_t w, out;               /* vi10, vi01: its w, and if it is out */
	uint32_t clip;
} loop1b48_carry;

typedef struct
{
	float32x4_t scales;     /* of the normals, of the positions, of the texture; 0 */
	float32x4_t c0, c1, c2, c3; /* vf04..07, in the order of their use from here on */
	float32x4_t l0, l1, l2; /* vf08..10 */
	float32x4_t p1, p0;     /* vf03, vf02 */
	float32x4_t k0, k1, k2, k3; /* vf11..14 */
	float32x4_t uv, k4;     /* vf16, vf15 */
} loop1b48_constants;

static inline uint32x4_t loop1b48_outside(float32x4_t c)
{
	float32x4_t w = vdupq_lane_f32(vget_high_f32(c), 1);
#if defined(__arm__)
	uint32x4_t r;
	__asm__("vacgt.f32 %q0, %q1, %q2" : "=w"(r) : "w"(c), "w"(w));
	return r;
#else
	return vcagtq_f32(c, w);
#endif
}
static inline uint32x2_t loop1b48_any(uint32x4_t f)
{
	uint32x2_t d = vorr_u32(vget_low_u32(f), vget_high_u32(f));
	return vpmax_u32(d, d);
}
/* one load each: the compiler makes two of them otherwise. The constants are on the stack, which is only aligned on 8 bytes:
 * with :128 the console stops there (g102, g103), the simulator does not */
static inline float32x4_t loop1b48_next(const float* restrict* p)
{
#if defined(__arm__)
	float32x4_t r;
	__asm__("vld1.32 {%e0-%f0}, [%1:64]!" : "=w"(r), "+r"(*p) : "m"(*(const float(*)[4])*p));
	return r;
#else
	float32x4_t r = vld1q_f32(*p);
	*p += 4;
	return r;
#endif
}
/* vu_div1 for two, and nothing goes through the core's registers */
static inline float32x2_t loop1b48_div(float32x2_t w)
{
#if defined(__arm__)
	register float32x2_t y __asm__("d14") = w;
	register float32x2_t d __asm__("d15");
	__asm__("vdiv.f32 s30, %2, s28\n\tvdiv.f32 s31, %2, s29" : "=&w"(d) : "w"(y), "t"(1.0f));
	return vreinterpret_f32_u32(vmin_u32(vreinterpret_u32_s32(vmin_s32(vreinterpret_s32_f32(d), vdup_n_s32(0x7F7FFFFF))), vdup_n_u32(0xFF7FFFFFu)));
#else
	const float32x2_t q = {vu_div1(vget_lane_f32(w, 0)), vu_div1(vget_lane_f32(w, 1))};
	return q;
#endif
}
static inline float32x4_t loop1b48_colour(float32x4_t c, float32x4_t w)
{
	int32x4_t i = vcvtq_s32_f32(VU_SMAX(VU_SMIN(c, vdupq_n_f32(255.0f)), vdupq_n_f32(0.0f)));
	return vreinterpretq_f32_s32(vsetq_lane_s32(vgetq_lane_s32(vreinterpretq_s32_f32(w), 3), i, 3));
}

/* n turns (an even number) from address a, bones listed from b. The bones and their list are after the vertices, that end at
 * address end: otherwise the translated loop does it, one of them could be written over */
static __attribute__((noinline)) int loop1b48(uint32_t* mem, int32_t a, int32_t b, int32_t end, int n, const loop1b48_constants* restrict k, loop1b48_carry* restrict carry)
{
	float* restrict v = (float*)(mem + a * 4);
	const uint32_t* list = mem + b * 4;
	const uint32x4_t xyz = VU_MASK(14);
	const uint32x2_t first = {~0u, 0};
	const uint32x2_t adc = {0xFFFF8008u, 0xFFFF8008u};
	const float32x4_t minus1 = vdupq_n_f32(-1.0f), zero = vdupq_n_f32(0.0f);
	const float32x4_t most = vdupq_n_f32(255.0f);
	const float32x4_t colourW = vdupq_lane_f32(vget_high_f32(carry->col3), 1);
	uint32x2_t out1 = vdup_n_u32((carry->clip & 0x3F) ? ~0u : 0), out2 = vdup_n_u32((carry->clip & 0xFC0) ? ~0u : 0);
	const uint32_t room = 0x3FC - (uint32_t)end;
	int done = 0;
	float32x4_t ca = zero, cb = zero, sb = zero, old = zero, raw0 = zero, raw1 = carry->col1, before = zero;
	float32x2_t uvb = vdup_n_f32(0);
	uint32x2_t e = vdup_n_u32(0);
	float32x2_t q = vdup_n_f32(0);

	if((b < end) || (end > 0x3FC)) return 0;
	if((((list[0] & 0xFFFF) - (uint32_t)end) > room) || (((list[8] & 0xFFFF) - (uint32_t)end) > room)) return 0;
	/* what is still to come of the three before */
	{
		int32x4_t i = vcvtq_n_s32_f32(vmulq_n_f32(carry->s, carry->q), 4);
		float32x4_t st = vmulq_n_f32(carry->uv, carry->q);
		int16_t w = (int16_t)(carry->w | ((int16_t)(0 - carry->out) & (int32_t)0xFFFF8008));
		vst1q_f32(v - 4, vreinterpretq_f32_s32(vsetq_lane_s32(w, i, 3)));
		vst1q_f32(v - 12, vcombine_f32(vget_low_f32(st), vset_lane_f32(vgetq_lane_f32(carry->s, 3), vget_high_f32(st), 1)));
#define THREE(p, x) { float32x4_t x_ = (x); vst1_f32((p), vget_low_f32(x_)); vst1q_lane_f32((p) + 2, x_, 2); }
		THREE(v - 32, loop1b48_colour(carry->col3, zero))
		THREE(v - 20, loop1b48_colour(carry->col2, zero))
		THREE(v - 8, loop1b48_colour(vaddq_f32(carry->col1, k->k4), zero))
#undef THREE
	}
	for(; done < n; done += 2)
	{
		const uint32_t boneA = list[0] & 0xFFFF, boneB = list[8] & 0xFFFF;
		if(((boneA - (uint32_t)end) > room) || ((boneB - (uint32_t)end) > room)) break;
		const float* ma = (const float*)(mem + boneA * 4);
		const float* mb = (const float*)(mem + boneB * 4);
		list += 16;
		old = cb;
		const float* restrict c = (const float*)k;
		float32x4_t r = loop1b48_next(&c);
		float32x2_t sc = vget_low_f32(r), su = vget_high_f32(r);
		/* normals, positions */
		float32x4_t na = vcvtq_f32_s32(vld1q_s32((const int32_t*)v + 4)), nb = vcvtq_f32_s32(vld1q_s32((const int32_t*)v + 16));
		int32x4_t ia = vld1q_s32((const int32_t*)v + 8), ib = vld1q_s32((const int32_t*)v + 20);
		float32x4_t pa = vcvtq_f32_s32(ia), pb = vcvtq_f32_s32(ib);
		na = vmlaq_lane_f32(minus1, na, sc, 0);
		nb = vmlaq_lane_f32(minus1, nb, sc, 0);
		pa = vmulq_lane_f32(pa, sc, 1);
		pb = vmulq_lane_f32(pb, sc, 1);
		int32x2_t wa = vshr_n_s32(vshl_n_s32(vdup_lane_s32(vget_high_s32(ia), 1), 16), 16), wb = vshr_n_s32(vshl_n_s32(vdup_lane_s32(vget_high_s32(ib), 1), 16), 16);
		/* by the bone */
		float32x4_t t;
		r = vld1q_f32(ma), t = vld1q_f32(mb);
		float32x4_t mna = vmulq_lane_f32(r, vget_low_f32(na), 0), mnb = vmulq_lane_f32(t, vget_low_f32(nb), 0);
		float32x4_t mpa = vmulq_lane_f32(r, vget_low_f32(pa), 0), mpb = vmulq_lane_f32(t, vget_low_f32(pb), 0);
		r = vld1q_f32(ma + 4), t = vld1q_f32(mb + 4);
		mna = vmlaq_lane_f32(mna, r, vget_low_f32(na), 1), mnb = vmlaq_lane_f32(mnb, t, vget_low_f32(nb), 1);
		mpa = vmlaq_lane_f32(mpa, r, vget_low_f32(pa), 1), mpb = vmlaq_lane_f32(mpb, t, vget_low_f32(pb), 1);
		r = vld1q_f32(ma + 8), t = vld1q_f32(mb + 8);
		mna = vmlaq_lane_f32(mna, r, vget_high_f32(na), 0), mnb = vmlaq_lane_f32(mnb, t, vget_high_f32(nb), 0);
		mpa = vmlaq_lane_f32(mpa, r, vget_high_f32(pa), 0), mpb = vmlaq_lane_f32(mpb, t, vget_high_f32(pb), 0);
		mpa = vaddq_f32(mpa, vld1q_f32(ma + 12)), mpb = vaddq_f32(mpb, vld1q_f32(mb + 12));
		/* in the volume */
		r = loop1b48_next(&c);
		ca = vmulq_lane_f32(r, vget_low_f32(mpa), 0), cb = vmulq_lane_f32(r, vget_low_f32(mpb), 0);
		r = loop1b48_next(&c);
		ca = vmlaq_lane_f32(ca, r, vget_low_f32(mpa), 1), cb = vmlaq_lane_f32(cb, r, vget_low_f32(mpb), 1);
		r = loop1b48_next(&c);
		ca = vmlaq_lane_f32(ca, r, vget_high_f32(mpa), 0), cb = vmlaq_lane_f32(cb, r, vget_high_f32(mpb), 0);
		r = loop1b48_next(&c);
		ca = vaddq_f32(ca, r), cb = vaddq_f32(cb, r);
		/* light */
		r = loop1b48_next(&c);
		float32x4_t la = vmulq_lane_f32(r, vget_low_f32(mna), 0), lb = vmulq_lane_f32(r, vget_low_f32(mnb), 0);
		r = loop1b48_next(&c);
		la = vmlaq_lane_f32(la, r, vget_low_f32(mna), 1), lb = vmlaq_lane_f32(lb, r, vget_low_f32(mnb), 1);
		r = loop1b48_next(&c);
		la = vmlaq_lane_f32(la, r, vget_high_f32(mna), 0), lb = vmlaq_lane_f32(lb, r, vget_high_f32(mnb), 0);
		/* on the screen */
		r = loop1b48_next(&c);
		float32x4_t sa = vmulq_lane_f32(r, vget_high_f32(ca), 1);
		sb = vmulq_lane_f32(r, vget_high_f32(cb), 1);
		r = loop1b48_next(&c);
		sa = vmlaq_f32(sa, r, ca), sb = vmlaq_f32(sb, r, cb);
		float32x2_t w = vtrn_f32(vget_high_f32(sa), vget_high_f32(sb)).val[1]; /* both w */
		la = VU_SMAX(la, zero), lb = VU_SMAX(lb, zero);
		uint32x2_t outA = loop1b48_any(loop1b48_outside(ca)), outB = loop1b48_any(loop1b48_outside(cb));
		/* colour */
		r = loop1b48_next(&c);
		float32x4_t ka = vmulq_lane_f32(r, vget_low_f32(la), 0), kb = vmulq_lane_f32(r, vget_low_f32(lb), 0);
		r = loop1b48_next(&c);
		ka = vmlaq_lane_f32(ka, r, vget_low_f32(la), 1), kb = vmlaq_lane_f32(kb, r, vget_low_f32(lb), 1);
		r = loop1b48_next(&c);
		ka = vmlaq_lane_f32(ka, r, vget_high_f32(la), 0), kb = vmlaq_lane_f32(kb, r, vget_high_f32(lb), 0);
		r = loop1b48_next(&c);
		ka = vmlaq_lane_f32(ka, r, vget_high_f32(la), 1), kb = vmlaq_lane_f32(kb, r, vget_high_f32(lb), 1);
		q = loop1b48_div(w);
		before = raw1, raw0 = ka, raw1 = kb;
		/* texture */
		float32x2_t uva = vcvt_f32_s32(vld1_s32((const int32_t*)v));
		uvb = vcvt_f32_s32(vld1_s32((const int32_t*)v + 12));
		r = loop1b48_next(&c);
		uva = vmul_lane_f32(uva, su, 0), uvb = vmul_lane_f32(uvb, su, 0);
		uva = vadd_f32(uva, vget_low_f32(r)), uvb = vadd_f32(uvb, vget_low_f32(r));
		r = loop1b48_next(&c);
		ka = vaddq_f32(ka, r), kb = vaddq_f32(kb, r);
		ka = VU_SMAX(VU_SMIN(ka, most), zero), kb = VU_SMAX(VU_SMIN(kb, most), zero);
		uint32x2_t o = vorr_u32(vorr_u32(outA, out1), out2);
		e = vorr_u32(vorr_u32(outB, outA), out1);
		out1 = outB, out2 = outA;
		ka = vreinterpretq_f32_s32(vcvtq_s32_f32(ka)), kb = vreinterpretq_f32_s32(vcvtq_s32_f32(kb));
		const float32x2x2_t qw = vtrn_f32(q, w);
		float32x4_t xa = vreinterpretq_f32_s32(vcvtq_n_s32_f32(vmulq_lane_f32(sa, q, 0), 4));
		float32x2_t ta = vmul_lane_f32(uva, q, 0);
		uint32x2_t ea = vorr_u32(vreinterpret_u32_s32(wa), vand_u32(o, adc)), eb = vorr_u32(vreinterpret_u32_s32(wb), vand_u32(e, adc));
		vst1q_f32(v + 4, vbslq_f32(xyz, ka, colourW));
		vst1q_f32(v + 16, vbslq_f32(xyz, kb, colourW));
		vst1_f32(v, ta);
		vst1_f32(v + 2, qw.val[0]);
		float32x4_t xb = vreinterpretq_f32_s32(vcvtq_n_s32_f32(vmulq_lane_f32(sb, q, 1), 4));
		float32x2_t tb = vmul_lane_f32(uvb, q, 1);
		vst1_f32(v + 8, vget_low_f32(xa));
		vst1_u32((uint32_t*)v + 10, vbsl_u32(first, vreinterpret_u32_f32(vget_high_f32(xa)), ea));
		vst1_f32(v + 12, tb);
		vst1_f32(v + 14, qw.val[1]);
		vst1_f32(v + 20, vget_low_f32(xb));
		vst1_u32((uint32_t*)v + 22, vbsl_u32(first, vreinterpret_u32_f32(vget_high_f32(xb)), eb));
		v += 24;
	}
	if(done == 0) return 0;
	/* As the microcode has them after a whole turn. The fourth fields of vf17, vf18 and vf19 are constants. */
	carry->col3 = VU_SEL(14, VU_SMAX(VU_SMIN(vaddq_f32(before, k->k4), most), zero), carry->col3);
	carry->col2 = VU_SMIN(vaddq_f32(raw0, k->k4), most);
	carry->col1 = VU_SEL(14, raw1, carry->col1);
	carry->s = sb;
	carry->uv = VU_SEL(12, vcombine_f32(uvb, uvb), carry->uv);
	carry->q = vget_lane_f32(q, 1);
	carry->q_before = vget_lane_f32(q, 0);
	carry->w = ((const int32_t*)v)[-1]; /* with 0x8008 already: it is put there again */
	carry->out = vget_lane_u32(e, 0) & 1;
	carry->clip = vu_clip(vu_clip((done > 2) ? vu_clip(0, old, old) : carry->clip, ca, ca), cb, cb);
	return done;
}

/* In the translated program, where its own loop would start: turns + 1 of them are left, one at least is left to it */
#ifdef LOOP1B48_OFF
#define LOOP1B48_HERE(turns)
#else
#define LOOP1B48_HERE(turns) \
	if((turns) >= 4) \
	{ \
		const loop1b48_constants k_ = {{vu_f(0x3c042108), VU_GET(vf18, 3), VU_GET(vf19, 3), 0}, vf4, vf5, vf6, vf7, vf8, vf9, vf10, vf3, vf2, vf11, vf12, vf13, vf14, vf16, vf15}; \
		loop1b48_carry y_ = {vf17, vf22, vf18, vf21, vf19, q_hold, q, vi10, vi1, clip}; \
		const int done_ = loop1b48(mem, vi7, vi9, vi8, (turns) & ~1, &k_, &y_); \
		if(done_) \
		{ \
			vf17 = y_.col3, vf22 = y_.col2, vf18 = y_.col1, vf21 = y_.s, vf19 = y_.uv; \
			q_hold = y_.q, q = y_.q_before, vi10 = y_.w, vi1 = y_.out, clip = y_.clip; \
			vi7 += 3 * done_, vi9 += 2 * done_; \
			goto L_1b48; \
		} \
	}
#endif
