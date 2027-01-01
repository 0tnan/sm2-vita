/* 128-bit MMI and VU0 macro-mode helpers for ee2c.py output. They work on
 * the registers held in ee_state (the generator stores the operands first
 * and reloads the result). Lanes: x = f[0] ... w = f[3]; dest mask bit 3 = x. */
#ifndef EE_OPS_H
#define EE_OPS_H
#include "ee_rt.h"

/* ---- MMI ------------------------------------------------------------- */
#define EE_LANES(n, T, F, body)            \
	do                                     \
	{                                      \
		ee_q _r;                           \
		for(int k = 0; k < (n); k++)       \
			_r.F[k] = (T)(body);           \
		*d = _r;                           \
	} while(0)

EE_INLINE void ee_paddw(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(4, uint32_t, w, a->w[k] + b->w[k]); }
EE_INLINE void ee_psubw(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(4, uint32_t, w, a->w[k] - b->w[k]); }
EE_INLINE void ee_paddh(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(8, uint16_t, h, a->h[k] + b->h[k]); }
EE_INLINE void ee_psubh(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(8, uint16_t, h, a->h[k] - b->h[k]); }
EE_INLINE void ee_paddb(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(16, uint8_t, b, a->b[k] + b->b[k]); }
EE_INLINE void ee_psubb(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(16, uint8_t, b, a->b[k] - b->b[k]); }
EE_INLINE void ee_pcgtw(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(4, uint32_t, w, a->sw[k] > b->sw[k] ? ~0u : 0u); }
EE_INLINE void ee_pcgth(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(8, uint16_t, h, a->sh[k] > b->sh[k] ? 0xFFFF : 0); }
EE_INLINE void ee_pcgtb(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(16, uint8_t, b, a->sb[k] > b->sb[k] ? 0xFF : 0); }
EE_INLINE void ee_pceqw(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(4, uint32_t, w, a->w[k] == b->w[k] ? ~0u : 0u); }
EE_INLINE void ee_pceqh(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(8, uint16_t, h, a->h[k] == b->h[k] ? 0xFFFF : 0); }
EE_INLINE void ee_pceqb(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(16, uint8_t, b, a->b[k] == b->b[k] ? 0xFF : 0); }
EE_INLINE void ee_pmaxw(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(4, int32_t, sw, a->sw[k] > b->sw[k] ? a->sw[k] : b->sw[k]); }
EE_INLINE void ee_pminw(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(4, int32_t, sw, a->sw[k] < b->sw[k] ? a->sw[k] : b->sw[k]); }
EE_INLINE void ee_pmaxh(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(8, int16_t, sh, a->sh[k] > b->sh[k] ? a->sh[k] : b->sh[k]); }
EE_INLINE void ee_pminh(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(8, int16_t, sh, a->sh[k] < b->sh[k] ? a->sh[k] : b->sh[k]); }
EE_INLINE int32_t ee_sat16(int32_t v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
EE_INLINE int64_t ee_sat32(int64_t v) { return v > 0x7FFFFFFF ? 0x7FFFFFFF : v < -0x80000000LL ? -0x80000000LL : v; }
EE_INLINE void ee_paddsh(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(8, int16_t, sh, ee_sat16(a->sh[k] + b->sh[k])); }
EE_INLINE void ee_psubsh(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(8, int16_t, sh, ee_sat16(a->sh[k] - b->sh[k])); }
EE_INLINE void ee_paddsw(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(4, int32_t, sw, ee_sat32((int64_t)a->sw[k] + b->sw[k])); }
EE_INLINE void ee_psubsw(ee_q* d, const ee_q* a, const ee_q* b) { EE_LANES(4, int32_t, sw, ee_sat32((int64_t)a->sw[k] - b->sw[k])); }
EE_INLINE void ee_padduw(ee_q* d, const ee_q* a, const ee_q* b)
{
	EE_LANES(4, uint32_t, w, ((uint64_t)a->w[k] + b->w[k]) > 0xFFFFFFFFull ? 0xFFFFFFFFu : a->w[k] + b->w[k]);
}
EE_INLINE void ee_padduh(ee_q* d, const ee_q* a, const ee_q* b)
{
	EE_LANES(8, uint16_t, h, (uint32_t)a->h[k] + b->h[k] > 0xFFFF ? 0xFFFF : a->h[k] + b->h[k]);
}
EE_INLINE void ee_paddub(ee_q* d, const ee_q* a, const ee_q* b)
{
	EE_LANES(16, uint8_t, b, (uint32_t)a->b[k] + b->b[k] > 0xFF ? 0xFF : a->b[k] + b->b[k]);
}
EE_INLINE void ee_psubuh(ee_q* d, const ee_q* a, const ee_q* b)
{
	EE_LANES(8, uint16_t, h, a->h[k] > b->h[k] ? a->h[k] - b->h[k] : 0);
}
EE_INLINE void ee_psubub(ee_q* d, const ee_q* a, const ee_q* b)
{
	EE_LANES(16, uint8_t, b, a->b[k] > b->b[k] ? a->b[k] - b->b[k] : 0);
}
EE_INLINE void ee_pand(ee_q* d, const ee_q* a, const ee_q* b) { d->d[0] = a->d[0] & b->d[0]; d->d[1] = a->d[1] & b->d[1]; }
EE_INLINE void ee_por(ee_q* d, const ee_q* a, const ee_q* b) { d->d[0] = a->d[0] | b->d[0]; d->d[1] = a->d[1] | b->d[1]; }
EE_INLINE void ee_pxor(ee_q* d, const ee_q* a, const ee_q* b) { d->d[0] = a->d[0] ^ b->d[0]; d->d[1] = a->d[1] ^ b->d[1]; }
EE_INLINE void ee_pnor(ee_q* d, const ee_q* a, const ee_q* b) { d->d[0] = ~(a->d[0] | b->d[0]); d->d[1] = ~(a->d[1] | b->d[1]); }
/* interleaves: rs = a (upper source), rt = b */
EE_INLINE void ee_pextlw(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	r.w[0] = b->w[0]; r.w[1] = a->w[0]; r.w[2] = b->w[1]; r.w[3] = a->w[1];
	*d = r;
}
EE_INLINE void ee_pextuw(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	r.w[0] = b->w[2]; r.w[1] = a->w[2]; r.w[2] = b->w[3]; r.w[3] = a->w[3];
	*d = r;
}
EE_INLINE void ee_pextlh(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	for(int k = 0; k < 4; k++) { r.h[2 * k] = b->h[k]; r.h[2 * k + 1] = a->h[k]; }
	*d = r;
}
EE_INLINE void ee_pextuh(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	for(int k = 0; k < 4; k++) { r.h[2 * k] = b->h[4 + k]; r.h[2 * k + 1] = a->h[4 + k]; }
	*d = r;
}
EE_INLINE void ee_pextlb(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	for(int k = 0; k < 8; k++) { r.b[2 * k] = b->b[k]; r.b[2 * k + 1] = a->b[k]; }
	*d = r;
}
EE_INLINE void ee_pextub(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	for(int k = 0; k < 8; k++) { r.b[2 * k] = b->b[8 + k]; r.b[2 * k + 1] = a->b[8 + k]; }
	*d = r;
}
EE_INLINE void ee_ppacw(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	r.w[0] = b->w[0]; r.w[1] = b->w[2]; r.w[2] = a->w[0]; r.w[3] = a->w[2];
	*d = r;
}
EE_INLINE void ee_ppach(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	for(int k = 0; k < 4; k++) { r.h[k] = b->h[2 * k]; r.h[4 + k] = a->h[2 * k]; }
	*d = r;
}
EE_INLINE void ee_ppacb(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	for(int k = 0; k < 8; k++) { r.b[k] = b->b[2 * k]; r.b[8 + k] = a->b[2 * k]; }
	*d = r;
}
EE_INLINE void ee_pcpyld(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	r.d[0] = b->d[0]; r.d[1] = a->d[0];
	*d = r;
}
EE_INLINE void ee_pcpyud(ee_q* d, const ee_q* a, const ee_q* b)
{
	ee_q r;
	r.d[0] = a->d[1]; r.d[1] = b->d[1];
	*d = r;
}
EE_INLINE void ee_pcpyh(ee_q* d, const ee_q* b)
{
	ee_q r;
	for(int k = 0; k < 4; k++) { r.h[k] = b->h[0]; r.h[4 + k] = b->h[4]; }
	*d = r;
}
EE_INLINE void ee_pexcw(ee_q* d, const ee_q* b)
{
	ee_q r;
	r.w[0] = b->w[0]; r.w[1] = b->w[2]; r.w[2] = b->w[1]; r.w[3] = b->w[3];
	*d = r;
}
EE_INLINE void ee_pexew(ee_q* d, const ee_q* b)
{
	ee_q r;
	r.w[0] = b->w[2]; r.w[1] = b->w[1]; r.w[2] = b->w[0]; r.w[3] = b->w[3];
	*d = r;
}
EE_INLINE void ee_prot3w(ee_q* d, const ee_q* b)
{
	ee_q r;
	r.w[0] = b->w[1]; r.w[1] = b->w[2]; r.w[2] = b->w[0]; r.w[3] = b->w[3];
	*d = r;
}
EE_INLINE void ee_pabsw(ee_q* d, const ee_q* b) { EE_LANES(4, int32_t, sw, b->sw[k] == INT32_MIN ? INT32_MAX : (b->sw[k] < 0 ? -b->sw[k] : b->sw[k])); }
EE_INLINE void ee_pabsh(ee_q* d, const ee_q* b) { EE_LANES(8, int16_t, sh, b->sh[k] == INT16_MIN ? INT16_MAX : (b->sh[k] < 0 ? -b->sh[k] : b->sh[k])); }
#define EE_SHIFT(name, n, T, F, expr)                                  \
	EE_INLINE void ee_##name(ee_q* d, const ee_q* b, int sa)       \
	{                                                                  \
		EE_LANES(n, T, F, expr);                                       \
	}
EE_SHIFT(psllh, 8, uint16_t, h, (uint16_t)(b->h[k] << (sa & 15)))
EE_SHIFT(psrlh, 8, uint16_t, h, (uint16_t)(b->h[k] >> (sa & 15)))
EE_SHIFT(psrah, 8, int16_t, sh, (int16_t)(b->sh[k] >> (sa & 15)))
EE_SHIFT(psllw, 4, uint32_t, w, b->w[k] << (sa & 31))
EE_SHIFT(psrlw, 4, uint32_t, w, b->w[k] >> (sa & 31))
EE_SHIFT(psraw, 4, int32_t, sw, b->sw[k] >> (sa & 31))
/* rd = low 128 bits of (rs:rt) >> sa (sa in bits, Play! keeps SA * 8) */
EE_INLINE void ee_qfsrv(ee_q* d, const ee_q* a, const ee_q* b, uint32_t sa)
{
	uint8_t buf[32];
	memcpy(buf, b, 16);
	memcpy(buf + 16, a, 16);
	unsigned by = (sa >> 3) & 31;
	ee_q r;
	for(int k = 0; k < 16; k++) r.b[k] = by + k < 32 ? buf[by + k] : 0;
	*d = r;
}
/* parallel multiply halfwords: rd/LO/HI as in the EE manual */
EE_INLINE void ee_pmulth(ee_state* s, ee_q* d, const ee_q* a, const ee_q* b, int64_t* lo, int64_t* hi,
                             int64_t* lo1, int64_t* hi1)
{
	int32_t p[8];
	for(int k = 0; k < 8; k++) p[k] = (int32_t)a->sh[k] * b->sh[k];
	ee_q L, H, r;
	L.sw[0] = p[0]; L.sw[1] = p[1]; H.sw[0] = p[2]; H.sw[1] = p[3];
	L.sw[2] = p[4]; L.sw[3] = p[5]; H.sw[2] = p[6]; H.sw[3] = p[7];
	r.sw[0] = p[0]; r.sw[1] = p[2]; r.sw[2] = p[4]; r.sw[3] = p[6];
	*lo = L.sd[0]; *lo1 = L.sd[1];
	*hi = H.sd[0]; *hi1 = H.sd[1];
	(void)s;
	*d = r;
}

/* ---- VU0 macro mode ------------------------------------------------- */
/* Semantics of Play!'s COP2 macro mode (VUShared.cpp, compile hints 0):
 * - operand clamping (+-inf/NaN -> +-FLT_MAX) on fs and/or ft depending on
 *   the operation (cfs/cft below, same table as vu2c.py VU2C_PLAY_CLAMP);
 * - MAC flags (Z bits 3..0 = x..w, S bits 7..4) of the last FMAC operation:
 *   EE-side pipeTime never advances, so cfc2 vi17 always sees the newest
 *   value; kept in s->mf (ee2c only computes them in functions that read them);
 * - DIV/SQRT/RSQRT write Q at once (the pipeline is flushed) and DF. */
#define EE_VD(mask, k) ((mask) & (8 >> (k)))
EE_INLINE void ee_vwrite(ee_q* d, const float r[4], int mask)
{
	for(int k = 0; k < 4; k++)
		if(EE_VD(mask, k)) d->f[k] = r[k];
}
EE_INLINE void ee_vflags(ee_state* s, const ee_q* d, int mask)
{
	uint32_t m = 0;
	for(int k = 0; k < 4; k++)
		if(EE_VD(mask, k))
		{
			if(d->f[k] == 0.0f) m |= 8u >> k;
			if(d->w[k] >> 31) m |= 0x80u >> k;
		}
	s->mf = m;
}
/* MAX/MINI compare the raw bits as sign-magnitude integers */
EE_INLINE int32_t ee_vkey(float f)
{
	int32_t i = (int32_t)ee_b(f);
	return i ^ (int32_t)((uint32_t)(i >> 31) >> 1);
}
/* op: 0 add, 1 sub, 2 mul, 3 madd (acc + a*b), 4 msub (acc - a*b), 5 max, 6 min */
EE_INLINE float ee_vop1(int op, float acc, float a, float b)
{
	switch(op)
	{
	case 0: return a + b;
	case 1: return a - b;
	case 2: return a * b;
	case 3: return acc + a * b;
	case 4: return acc - a * b;
	case 5: return ee_vkey(a) > ee_vkey(b) ? a : b;
	default: return ee_vkey(a) < ee_vkey(b) ? a : b;
	}
}
/* bc: 0..3 broadcast field of b; -1 whole vector; 4 scalar sc.
 * cfs/cft: clamp the operands; fl: update the MAC flags */
#ifdef __ARM_NEON
/* NEON for the clamps and the flags (integer and compare work only: NEON
 * float arithmetic ignores the rounding mode), VFP scalar ops for the
 * arithmetic (round toward zero like Play!) */
#include <arm_neon.h>
EE_INLINE uint32x4_t ee_vclamp4(uint32x4_t x)
{
#ifndef EE_NO_CLAMP
	x = vreinterpretq_u32_s32(vminq_s32(vreinterpretq_s32_u32(x), EE_CLQ_HI));
	x = vminq_u32(x, EE_CLQ_LO);
#endif
	return x;
}
EE_INLINE void ee_vflags4(ee_state* s, const ee_q* d, int mask)
{
	float32x4_t fr = vld1q_f32(d->f);
	uint32x4_t z = vceqq_f32(fr, vdupq_n_f32(0.0f));
	uint32x4_t sg = vcltq_s32(vreinterpretq_s32_f32(fr), vdupq_n_s32(0));
	/* Z bits 3..0 and S bits 7..4 for x..w, lanes outside the mask clear */
	const uint32x4_t wz = {(mask & 8) ? 8u : 0, (mask & 4) ? 4u : 0, (mask & 2) ? 2u : 0, (mask & 1) ? 1u : 0};
	const uint32x4_t ws = {(mask & 8) ? 0x80u : 0, (mask & 4) ? 0x40u : 0, (mask & 2) ? 0x20u : 0,
	                       (mask & 1) ? 0x10u : 0};
	uint32x4_t m = vorrq_u32(vandq_u32(z, wz), vandq_u32(sg, ws));
	uint32x2_t h = vorr_u32(vget_low_u32(m), vget_high_u32(m));
	h = vorr_u32(h, vrev64_u32(h));
	s->mf = vget_lane_u32(h, 0);
}
#if defined(__arm__) && !defined(EE_PLAIN)
#include "vfp4.h"
/* d = r for the fields of the mask */
EE_INLINE void ee_vput(ee_q* d, float32x4_t r, int mask)
{
	if((mask & 15) != 15)
	{
		float32x4_t o = vld1q_f32(d->f);
		if(mask & 8) EE_S2("vmov.f32", o, 0, r, 0);
		if(mask & 4) EE_S2("vmov.f32", o, 1, r, 1);
		if(mask & 2) EE_S2("vmov.f32", o, 2, r, 2);
		if(mask & 1) EE_S2("vmov.f32", o, 3, r, 3);
		r = o;
	}
	vst1q_f32(d->f, r);
}
EE_INLINE int32x4_t ee_vkey4(float32x4_t x)
{
	int32x4_t i = vreinterpretq_s32_f32(x);
	return veorq_s32(i, vreinterpretq_s32_u32(vshrq_n_u32(vreinterpretq_u32_s32(vshrq_n_s32(i, 31)), 1)));
}
EE_INLINE void ee_vop(ee_state* s, ee_q* d, int op, int mask, const ee_q* a, const ee_q* b, int bc, float sc,
                          int cfs, int cft, int fl)
{
	float32x4_t x = vld1q_f32(a->f), y = bc == 4 ? vdupq_n_f32(sc) : vld1q_f32(b->f), r;
	if(cfs) x = vreinterpretq_f32_u32(ee_vclamp4(vreinterpretq_u32_f32(x)));
	if(cft) y = vreinterpretq_f32_u32(ee_vclamp4(vreinterpretq_u32_f32(y)));
	if(op < 3)
	{
		/* the fields that are not written stay */
		if((mask & 15) == 15) EE_ANY(r);
		else r = vld1q_f32(d->f);
		if(op == 0) EE_SM("vadd.f32", r, x, y, mask, bc);
		else if(op == 1) EE_SM("vsub.f32", r, x, y, mask, bc);
		else EE_SM("vmul.f32", r, x, y, mask, bc);
		vst1q_f32(d->f, r);
	}
	else if(op == 3)
	{
		r = vld1q_f32(s->vacc.f);
		EE_SM("vmla.f32", r, x, y, mask, bc);
		ee_vput(d, r, d == &s->vacc ? 15 : mask);
	}
	else if(op == 4)
	{
		/* not vmls: it would change the sign of a NaN */
		float32x4_t m;
		EE_ANY(m);
		EE_SM("vmul.f32", m, x, y, mask, bc);
		r = vld1q_f32(s->vacc.f);
		EE_SM("vsub.f32", r, r, m, mask, -1);
		ee_vput(d, r, d == &s->vacc ? 15 : mask);
	}
	else
	{
		if(bc == 0) y = vdupq_lane_f32(vget_low_f32(y), 0);
		if(bc == 1) y = vdupq_lane_f32(vget_low_f32(y), 1);
		if(bc == 2) y = vdupq_lane_f32(vget_high_f32(y), 0);
		if(bc == 3) y = vdupq_lane_f32(vget_high_f32(y), 1);
		int32x4_t i = ee_vkey4(x), j = ee_vkey4(y);
		r = vbslq_f32(op == 5 ? vcgtq_s32(i, j) : vcltq_s32(i, j), x, y);
		ee_vput(d, r, mask);
	}
	if(fl) ee_vflags4(s, d, mask);
}
#else
EE_INLINE void ee_vop(ee_state* s, ee_q* d, int op, int mask, const ee_q* a, const ee_q* b, int bc, float sc,
                          int cfs, int cft, int fl)
{
	ee_q ta, tb;
	const ee_q *pa = a, *pb = b;
	if(cfs)
	{
		vst1q_u32(ta.w, ee_vclamp4(vld1q_u32(a->w)));
		pa = &ta;
	}
	if(bc >= 0)
	{
		float y = bc < 4 ? b->f[bc] : sc;
		if(cft) y = ee_cl(y);
		tb.f[0] = tb.f[1] = tb.f[2] = tb.f[3] = y;
		pb = &tb;
	}
	else if(cft)
	{
		vst1q_u32(tb.w, ee_vclamp4(vld1q_u32(b->w)));
		pb = &tb;
	}
	float r[4];
#pragma GCC unroll 4
	for(int k = 0; k < 4; k++)
		if(EE_VD(mask, k)) r[k] = ee_vop1(op, s->vacc.f[k], pa->f[k], pb->f[k]);
#pragma GCC unroll 4
	for(int k = 0; k < 4; k++)
		if(EE_VD(mask, k)) d->f[k] = r[k];
	if(fl) ee_vflags4(s, d, mask);
}
#endif
#else
EE_INLINE void ee_vop(ee_state* s, ee_q* d, int op, int mask, const ee_q* a, const ee_q* b, int bc, float sc,
                          int cfs, int cft, int fl)
{
	float r[4];
	for(int k = 0; k < 4; k++)
	{
		float x = cfs ? ee_cl(a->f[k]) : a->f[k];
		float y = bc < 0 ? b->f[k] : bc < 4 ? b->f[bc] : sc;
		if(cft) y = ee_cl(y);
		r[k] = ee_vop1(op, s->vacc.f[k], x, y);
	}
	ee_vwrite(d, r, mask);
	if(fl) ee_vflags(s, d, mask);
}
#endif
#if defined(__arm__) && defined(__ARM_NEON) && !defined(EE_PLAIN)
EE_INLINE void ee_vopm(ee_state* s, ee_q* d, int sub, int mask, const ee_q* a, const ee_q* b, int fl)
{
	/* outer product: x = a.y*b.z, y = a.z*b.x, z = a.x*b.y */
	float32x4_t x = vld1q_f32(a->f), y = vld1q_f32(b->f), m, r;
	EE_ANY(m);
	EE_S3("vmul.f32", m, 0, x, 1, y, 2);
	EE_S3("vmul.f32", m, 1, x, 2, y, 0);
	EE_S3("vmul.f32", m, 2, x, 0, y, 1);
	if(sub)
	{
		r = vld1q_f32(s->vacc.f);
		EE_SM("vsub.f32", r, r, m, mask & 0xE, -1);
	}
	else r = m;
	ee_vput(d, r, mask & 0xE);
	if(fl) ee_vflags4(s, d, mask & 0xE);
}
#else
EE_INLINE void ee_vopm(ee_state* s, ee_q* d, int sub, int mask, const ee_q* a, const ee_q* b, int fl)
{
	/* outer product: x = a.y*b.z, y = a.z*b.x, z = a.x*b.y */
	float m[3] = {a->f[1] * b->f[2], a->f[2] * b->f[0], a->f[0] * b->f[1]};
	float r[4];
	for(int k = 0; k < 3; k++) r[k] = sub ? s->vacc.f[k] - m[k] : m[k];
	r[3] = 0;
	ee_vwrite(d, r, mask & 0xE);
	if(fl) ee_vflags(s, d, mask & 0xE);
}
#endif
EE_INLINE void ee_vitof(ee_q* d, const ee_q* a, int mask, int frac)
{
	float r[4];
	for(int k = 0; k < 4; k++) r[k] = (float)a->sw[k] / (float)(1 << frac);
	ee_vwrite(d, r, mask);
}
EE_INLINE void ee_vftoi(ee_q* d, const ee_q* a, int mask, int frac)
{
	for(int k = 0; k < 4; k++)
		if(EE_VD(mask, k)) d->sw[k] = ee_cvtw(a->f[k] * (float)(1 << frac));
}
EE_INLINE uint32_t ee_vdivq(ee_state* s, float fs, float ft)
{
	s->df = !(ee_b(ft) & 0x7F800000u);
	if(s->df) return 0x7F7FFFFFu | ((ee_b(fs) ^ ee_b(ft)) & 0x80000000u);
	return ee_b(fs / ft);
}
EE_INLINE uint32_t ee_vrsqrtq(ee_state* s, float fs, float ft)
{
	s->df = !(ee_b(ft) & 0x7F800000u);
	if(s->df) return 0x7F7FFFFFu | ((ee_b(fs) ^ ee_b(ft)) & 0x80000000u);
	return ee_b(fs * (1.0f / __builtin_sqrtf(ft)));
}
EE_INLINE uint32_t ee_vsqrtq(ee_state* s, float ft)
{
	s->df = 0;
	return ee_b(__builtin_sqrtf(__builtin_fabsf(ft)));
}
#endif
