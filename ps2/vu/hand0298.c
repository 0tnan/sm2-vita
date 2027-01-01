/* SM2 VU1 microprogram 0x0298 (overlay group 3588958067, 13 % of the city's
 * VU1 work), rewritten by hand for the PS Vita CPU (Cortex-A9, NEON).
 *
 * Same entry and same results as the microprogram: GIF packets built in VU
 * memory, XGKICK addresses, VI registers. What it does, read from the four
 * paths of the microcode with vusym.py (see ../NOTES.md):
 *
 * - Header qword (at vi02): CLAMP_1 data in xy, sent as an A+D packet built
 *   at 0x39b; z = number of items. vi02/vi03 swap (input double buffer).
 * - Each item (4 qwords) is an upright box: base point P = (q0.x, itof q1.x,
 *   q0.y), height itof q1.y, horizontal axes a = (cos, 0, sin) and
 *   b = (-sin, 0, cos) with (sin, cos) = itof q1.zw * k - 1, half sizes
 *   itof q3.xy / 2, texture offsets itof q3.zw.
 * - Boxes closer to the camera than sqrt(m48.x) are skipped (distance to the
 *   vertical segment); closer than sqrt(vf01.y), depth is scaled by m48.z.
 * - Otherwise one packet at vi04 (vi04/vi05 swap after each kick): three
 *   4-vertex strips (ST, RGBA, XYZ2 per vertex). Strip 1: the side face on
 *   the camera's side of a; strip 2: the face on the camera's side of b;
 *   strip 3: the top. Side faces get perspective ST and a colour = height
 *   gradient + directional lights (vf04..vf07) on the face normal; the +a
 *   face is also fogged. The top has the constant colour vf10. If any of the
 *   8 corners is outside the clip volume, the strips are disabled (ADC).
 *
 * Arithmetic follows the VU's order of operations, so results are the same
 * bits as Play!'s (HAND_FAST_RCP=1 trades the exact 1/w for a NEON estimate
 * refined twice: a few last-bit differences).
 */
#include "vu_rt.h"

#ifndef HAND_FAST_RCP
#define HAND_FAST_RCP 0
#endif

#define QW(a) (mem + (((a) & 0x3FF) << 2))
#define LQ(a) vld1q_f32((const float*)QW(a))
#define INLINE static inline __attribute__((always_inline))

INLINE float u2f(uint32_t u)
{
	union { uint32_t u; float f; } c = {u};
	return c.f;
}

typedef struct
{
	float32x4_t m0, m1, m2, m3; /* view-projection rows (qwords 1013..1016) */
	float32x4_t vs, vo;         /* screen: vs * w + vo * clip (qwords 16, 1012) */
	float32x4_t n0, n1;         /* normal transform (qwords 30, 32) */
	float32x4_t l0, l1, l2, l3; /* lights (vf04..vf07) */
	float32x4_t gk, g0;         /* height gradient: g0 + gk * min(y, g0.w) */
	float32x4_t fogc, top;      /* fog colour (vf03), top colour (vf10) */
} K_t;

/* corner -> clip space -> screen; ORs the clip test into *out; returns XYZ2
 * (fixed 12.4, w = 0) and 1/w in lane 1 of *q */
INLINE int32x4_t project(float32x4_t c, const K_t* K, float32x4_t kz, uint32x4_t* out, float32x2_t* q)
{
	float32x2_t lo = vget_low_f32(c), hi = vget_high_f32(c);
	float32x4_t cl = vmulq_lane_f32(K->m0, lo, 0);
	cl = vmlaq_lane_f32(cl, K->m1, lo, 1);
	cl = vmlaq_lane_f32(cl, K->m2, hi, 0);
	cl = vaddq_f32(cl, K->m3);
	float32x2_t w = vget_high_f32(cl);
	*out = vorrq_u32(*out, vcagtq_f32(cl, vdupq_lane_f32(w, 1)));
	float32x4_t sc = vmlaq_f32(vmulq_lane_f32(K->vs, w, 1), K->vo, cl);
#if HAND_FAST_RCP
	float32x2_t sw = vget_high_f32(sc), r = vrecpe_f32(sw);
	r = vmul_f32(r, vrecps_f32(sw, r));
	r = vmul_f32(r, vrecps_f32(sw, r));
#else
	float32x2_t r = vdup_n_f32(1.0f / vgetq_lane_f32(sc, 3));
#endif
	*q = r;
	float32x4_t p = vmulq_lane_f32(sc, r, 1);
	return vcvtq_n_s32_f32(vmulq_f32(p, kz), 4);
}

/* only the clip test (the hidden bottom corner) */
INLINE void cliponly(float32x4_t c, const K_t* K, uint32x4_t* out)
{
	float32x2_t lo = vget_low_f32(c), hi = vget_high_f32(c);
	float32x4_t cl = vmulq_lane_f32(K->m0, lo, 0);
	cl = vmlaq_lane_f32(cl, K->m1, lo, 1);
	cl = vmlaq_lane_f32(cl, K->m2, hi, 0);
	cl = vaddq_f32(cl, K->m3);
	*out = vorrq_u32(*out, vcagtq_f32(cl, vdupq_lane_f32(vget_high_f32(cl), 1)));
}

/* lights on max(normal, 0), in the VU's order */
INLINE float32x4_t light(float32x4_t n, const K_t* K)
{
	n = vmaxq_f32(n, vdupq_n_f32(0.0f));
	float32x2_t lo = vget_low_f32(n), hi = vget_high_f32(n);
	float32x4_t r = vmulq_lane_f32(K->l0, lo, 0);
	r = vmlaq_lane_f32(r, K->l1, lo, 1);
	r = vmlaq_lane_f32(r, K->l2, hi, 0);
	return vmlaq_lane_f32(r, K->l3, hi, 1);
}

INLINE void st_rgb(uint32_t* q, float32x4_t c) /* clamp, ftoi0, keep alpha */
{
	int32x4_t v = vcvtq_s32_f32(vminq_f32(vmaxq_f32(c, vdupq_n_f32(0.0f)), vdupq_n_f32(255.0f)));
	vst1_s32((int32_t*)q, vget_low_s32(v));
	vst1q_lane_s32((int32_t*)q + 2, v, 2);
}
INLINE void st_st(uint32_t* q, float32x2_t st, float32x2_t qq) /* S*q, T*q, q; keep w */
{
	vst1_f32((float*)q, vmul_lane_f32(st, qq, 1));
	vst1_lane_f32((float*)q + 2, qq, 1);
}

typedef struct
{
	float32x4_t ap, am, B, H, kz; /* P + a hw, P - a hw, b axis, (0, h, 0), (1, 1, k, 0) */
	float32x2_t hwd;              /* half width, half depth */
	float32x2_t st[8];            /* (S, T) of the side-face vertices */
	float32x4_t na, nb;   /* face normals for the +a / +b sides (negated for -a / -b) */
	float32x4_t gb, gt;   /* gradient at the base and the top */
	float fog;            /* fog factor for the +a face */
} item_t;

/* one packet for the quadrant (SA, SB): the camera is on the SA side of a
 * and the SB side of b. Corners: X1 (SA, SB), X2 (SA, -SB), X3 (-SA, SB),
 * X4 (-SA, -SB); suffix t = top. */
INLINE void box(const int SA, const int SB, uint32_t* pk, const K_t* K, const item_t* I)
{
	const float32x4_t bs = SA > 0 ? I->ap : I->am, bo = SA > 0 ? I->am : I->ap;
	const float32x4_t X1 = SB > 0 ? vmlaq_lane_f32(bs, I->B, I->hwd, 1) : vmlsq_lane_f32(bs, I->B, I->hwd, 1);
	const float32x4_t X2 = SB > 0 ? vmlsq_lane_f32(bs, I->B, I->hwd, 1) : vmlaq_lane_f32(bs, I->B, I->hwd, 1);
	const float32x4_t X3 = SB > 0 ? vmlaq_lane_f32(bo, I->B, I->hwd, 1) : vmlsq_lane_f32(bo, I->B, I->hwd, 1);
	const float32x4_t X4 = SB > 0 ? vmlsq_lane_f32(bo, I->B, I->hwd, 1) : vmlaq_lane_f32(bo, I->B, I->hwd, 1);
	uint32x4_t out = vdupq_n_u32(0);
	const int32x4_t adcv = {0, 0, 0, 0x8000};
	/* vertex k: ST at qword 3k+1, RGBA at 3k+2, XYZ2 at 3k+3. Vertices 0-3:
	 * face on the SA side of a, corners (SA, +b), (SA, -b); 4-7: face on the
	 * SB side of b, corners (-a, SB), (+a, SB); 8-11: top (-a, +b), (+a, +b),
	 * (-a, -b), (+a, -b). Even pairs start a strip (ADC 0x8000). */
#define XYZ(k) ((int32_t*)pk + (3 * (k) + 3) * 4)
#define EMIT(k, x, q)                                                     \
	do                                                                    \
	{                                                                     \
		vst1q_s32(XYZ(k), ((k) & 2) ? (x) : vorrq_s32((x), adcv));        \
		if((k) < 8) st_st(pk + (3 * (k) + 1) * 4, I->st[(k) < 8 ? (k) : 0], (q)); \
	} while(0)
#define SLOT_A(sb, top) (((sb) > 0 ? 0 : 2) + (top))         /* corner (SA, sb) */
#define SLOT_B(sa, top) (4 + ((sa) > 0 ? 2 : 0) + (top))     /* corner (sa, SB) */
#define SLOT_T(sa, sb) (8 + ((sa) > 0) + ((sb) < 0 ? 2 : 0)) /* top corner (sa, sb) */
	int32x4_t x;
	float32x2_t q;
	x = project(X1, K, I->kz, &out, &q); /* (SA, SB) */
	EMIT(SLOT_A(SB, 0), x, q);
	EMIT(SLOT_B(SA, 0), x, q);
	x = project(vaddq_f32(X1, I->H), K, I->kz, &out, &q);
	EMIT(SLOT_A(SB, 1), x, q);
	EMIT(SLOT_B(SA, 1), x, q);
	EMIT(SLOT_T(SA, SB), x, q);
	x = project(X2, K, I->kz, &out, &q); /* (SA, -SB) */
	EMIT(SLOT_A(-SB, 0), x, q);
	x = project(vaddq_f32(X2, I->H), K, I->kz, &out, &q);
	EMIT(SLOT_A(-SB, 1), x, q);
	EMIT(SLOT_T(SA, -SB), x, q);
	x = project(X3, K, I->kz, &out, &q); /* (-SA, SB) */
	EMIT(SLOT_B(-SA, 0), x, q);
	x = project(vaddq_f32(X3, I->H), K, I->kz, &out, &q);
	EMIT(SLOT_B(-SA, 1), x, q);
	EMIT(SLOT_T(-SA, SB), x, q);
	cliponly(X4, K, &out); /* (-SA, -SB): only its top is drawn */
	x = project(vaddq_f32(X4, I->H), K, I->kz, &out, &q);
	EMIT(SLOT_T(-SA, -SB), x, q);
#undef EMIT
#undef SLOT_A
#undef SLOT_B
#undef SLOT_T
	for(int k = 8; k < 12; k++)
	{
		uint32_t* v = pk + (3 * k + 1) * 4;
		v[0] = 0;
		v[1] = 0;
		v[2] = 0x3f800000; /* ST (0, 0, 1) */
		vst1q_f32((float*)v + 4, K->top);
	}
	/* any corner outside the clip volume: no drawing kick (ADC) */
	uint32x2_t o = vorr_u32(vget_low_u32(out), vget_high_u32(out));
	if(vget_lane_u64(vreinterpret_u64_u32(o), 0))
	{
		static const uint8_t drawn[6] = {2, 3, 6, 7, 10, 11};
		for(int i = 0; i < 6; i++) XYZ(drawn[i])[3] = 0xFFFF;
	}
#undef XYZ

	/* colours: one light sum per face, base and top gradients */
	const float32x4_t la = light(SA > 0 ? I->na : vnegq_f32(I->na), K);
	const float32x4_t lb = light(SB > 0 ? I->nb : vnegq_f32(I->nb), K);
	float32x4_t cab = vaddq_f32(la, I->gb), cat = vaddq_f32(la, I->gt);
	if(SA > 0)
	{
		cab = vmlaq_n_f32(cab, vsubq_f32(K->fogc, cab), I->fog);
		cat = vmlaq_n_f32(cat, vsubq_f32(K->fogc, cat), I->fog);
	}
	const float32x4_t cbb = vaddq_f32(lb, I->gb), cbt = vaddq_f32(lb, I->gt);
	st_rgb(pk + 2 * 4, cab);
	st_rgb(pk + 5 * 4, cat);
	st_rgb(pk + 8 * 4, cab);
	st_rgb(pk + 11 * 4, cat);
	st_rgb(pk + 14 * 4, cbb);
	st_rgb(pk + 17 * 4, cbt);
	st_rgb(pk + 20 * 4, cbb);
	st_rgb(pk + 23 * 4, cbt);
}

void vu_prog(vu_state* s, uint32_t* mem, uint32_t entry)
{
	(void)entry;
	int32_t vi02 = s->vi[2], vi03 = s->vi[3], vi04 = s->vi[4], vi05 = s->vi[5];
	int32_t vi06, vi07 = vi02, vi01 = 0, vi10 = s->vi[10];

	/* header: CLAMP_1 as A+D (tag NLOOP 1 + EOP, rest from qword 19) */
	s->kicks[s->nkick++ & 63] = 0x13;
	s->kicks[s->nkick++ & 63] = 0x13;
	{
		uint32_t* hd = QW(vi07);
		uint32_t* ad = QW(0x39b);
		ad[4] = hd[0];
		ad[5] = hd[1];
		ad[6] = 8;
		ad[0] = 0xFFFF8001u;
		ad[1] = QW(19)[1];
		ad[2] = QW(19)[2];
		ad[3] = QW(19)[3];
		vi06 = (int16_t)hd[2];
	}
	s->kicks[s->nkick++ & 63] = 0x39b;
	{
		int32_t t = vi03;
		vi03 = vi02;
		vi02 = t;
	}
	vi07 = (vi07 + 1) & 0xFFFF;

	K_t K;
	K.m0 = LQ(1013), K.m1 = LQ(1014), K.m2 = LQ(1015), K.m3 = LQ(1016);
	K.vs = LQ(16), K.vo = LQ(1012), K.n0 = LQ(30), K.n1 = LQ(32);
	K.l0 = s->vf[4], K.l1 = s->vf[5], K.l2 = s->vf[6], K.l3 = s->vf[7];
	K.gk = LQ(1017), K.g0 = LQ(1018), K.fogc = s->vf[3], K.top = s->vf[10];
	const float32x4_t cam = s->vf[9], tsc = s->vf[8];
	const float32x2_t cxz = {vgetq_lane_f32(cam, 0), vgetq_lane_f32(cam, 2)};
	const float cy = vgetq_lane_f32(cam, 1);
	const float32x2_t farnear = {u2f(QW(48)[0]), vgetq_lane_f32(s->vf[1], 1)};
	const float zw = vgetq_lane_f32(s->vf[2], 0), gs = u2f(QW(1017)[3]);
	const float32x2_t ymax = vdup_n_f32(u2f(QW(1018)[3]));
	const float32x2_t tsxz = {vgetq_lane_f32(tsc, 0), vgetq_lane_f32(tsc, 2)};
	const float tsy = vgetq_lane_f32(tsc, 1);
	const float fog0 = u2f(QW(47)[0]), fog1 = u2f(QW(47)[1]), fogmax = u2f(QW(47)[3]);
	const float32x4_t kfar = {1.0f, 1.0f, 1.0f, 0.0f}, knear = {1.0f, 1.0f, u2f(QW(48)[2]), 0.0f};
	const float rscale = u2f(0x38000080u), t0 = u2f(0xbe4ccccdu); /* the microcode's I constants */

	for(;;)
	{
		const int32_t* it = (const int32_t*)QW(vi07);
		vi06 = (int16_t)(vi06 - 1);
		vi07 = (vi07 + 4) & 0xFFFF;

		/* distance to the vertical segment [py, py + h] */
		const float32x2_t pxz = vld1_f32((const float*)it);             /* (px, pz) */
		const float32x4_t f1 = vcvtq_f32_s32(vld1q_s32(it + 4));        /* (py, h, sin, cos) raw */
		const float py = vgetq_lane_f32(f1, 0), h = vgetq_lane_f32(f1, 1);
		const float32x2_t dxz = vsub_f32(cxz, pxz);
		const float dy = cy - py;
		float32x2_t ud = {dy - h, py - cy};
		ud = vmax_f32(ud, vdup_n_f32(0.0f));
		ud = vmul_f32(ud, ud);
		const float32x2_t dxz2 = vmul_f32(dxz, dxz);
		const float d2 = ((vget_lane_f32(dxz2, 0) + vget_lane_f32(dxz2, 1)) + vget_lane_f32(ud, 0)) + vget_lane_f32(ud, 1);
		const uint64_t cull = vget_lane_u64(vreinterpret_u64_f32(vsub_f32(vdup_n_f32(d2), farnear)), 0);
		if((uint32_t)cull >> 31) continue; /* too close: next item, no count check (as the VU) */

		/* which sides of the box face the camera */
		const float32x2_t sc = vsub_f32(vmul_n_f32(vget_high_f32(f1), rscale), vdup_n_f32(1.0f)); /* (sin, cos) */
		const float32x2_t cs = vrev64_f32(sc);                                                       /* (cos, sin) = a.xz */
		const float32x2_t bxz = vmul_f32(sc, (float32x2_t){-1.0f, 1.0f});                             /* (-sin, cos) = b.xz */
		const float32x2_t dc = vpadd_f32(vmul_f32(dxz, cs), vmul_f32(dxz, bxz));                     /* (dot a, dot b) */
		const uint64_t side = vget_lane_u64(vreinterpret_u64_f32(dc), 0);

		item_t I;
		const float32x4_t f3 = vcvtq_f32_s32(vld1q_s32(it + 12)); /* (width, depth, s offsets) */
		const float32x2_t hwd = vmul_n_f32(vget_low_f32(f3), 0.5f);
		const float32x2x2_t pp = vzip_f32(pxz, vget_low_f32(f1));     /* (px, py), (pz, h) */
		const float32x4_t P = vcombine_f32(pp.val[0], pp.val[1]);    /* w unused */
		const float32x2x2_t az = vzip_f32(cs, vdup_n_f32(0.0f)), bz = vzip_f32(bxz, vdup_n_f32(0.0f));
		const float32x4_t A = vcombine_f32(az.val[0], az.val[1]);
		I.B = vcombine_f32(bz.val[0], bz.val[1]);
		I.ap = vmlaq_lane_f32(P, A, hwd, 0);
		I.am = vmlsq_lane_f32(P, A, hwd, 0);
		I.hwd = hwd;
		I.H = vcombine_f32(vset_lane_f32(0.0f, vget_low_f32(f1), 0), vdup_n_f32(0.0f));
		I.kz = ((uint32_t)(cull >> 32) >> 31) ? knear : kfar;

		const float32x2_t s20 = vmul_n_f32(vget_high_f32(f3), gs);                    /* (s2, s0) */
		const float32x2_t s31 = vadd_f32(s20, vmul_f32(vget_low_f32(f3), tsxz));      /* (s3, s1) */
		const float32x2_t tt = {t0, h * tsy + t0};                                       /* (t0, t1) */
		float32x2x2_t z;
		z = vzip_f32(vdup_lane_f32(s20, 1), tt), I.st[0] = z.val[0], I.st[1] = z.val[1]; /* s0 */
		z = vzip_f32(vdup_lane_f32(s31, 1), tt), I.st[2] = z.val[0], I.st[3] = z.val[1]; /* s1 */
		z = vzip_f32(vdup_lane_f32(s20, 0), tt), I.st[4] = z.val[0], I.st[5] = z.val[1]; /* s2 */
		z = vzip_f32(vdup_lane_f32(s31, 0), tt), I.st[6] = z.val[0], I.st[7] = z.val[1]; /* s3 */

		const float32x2_t ys = vmin_f32((float32x2_t){py, py + h}, ymax);
		I.gb = vmlaq_lane_f32(K.g0, K.gk, ys, 0);
		I.gt = vmlaq_lane_f32(K.g0, K.gk, ys, 1);
		I.na = vmlaq_lane_f32(vmulq_lane_f32(K.n0, cs, 0), K.n1, cs, 1);
		I.nb = vmlaq_lane_f32(vmulq_lane_f32(K.n0, bxz, 0), K.n1, bxz, 1);

		uint32_t* pk = QW(vi04);
		const int sa = (int32_t)side > 0, sb = (int32_t)(side >> 32) > 0;
		if(sa)
		{
			/* fog on the +a face: distance with the depth axis weighted by vf02.x */
			const float d = __builtin_sqrtf(__builtin_fabsf((vget_lane_f32(dxz2, 0) + dy * dy) + zw * vget_lane_f32(dxz2, 1)));
			float32x2_t f = vmax_f32(vdup_n_f32((d - fog0) * fog1), vdup_n_f32(0.0f));
			I.fog = vget_lane_f32(vmin_f32(f, vdup_n_f32(fogmax)), 0);
			if(sb) box(1, 1, pk, &K, &I);
			else box(1, -1, pk, &K, &I);
		}
		else if(sb)
			box(-1, 1, pk, &K, &I);
		else
			box(-1, -1, pk, &K, &I);

		s->kicks[s->nkick++ & 63] = (uint32_t)vi04 & 0xFFFF;
#ifdef HAND_ON_KICK
		HAND_ON_KICK(s, mem, vi04); /* the box's packet, before the next one overwrites it (../gpu) */
#endif
		vi01 = vi04;
		vi04 = vi05;
		vi05 = vi01;
		vi10 = 0x8000;
		if(vi06 <= 0) break;
	}

	s->vi[1] = vi01;
	s->vi[2] = vi02;
	s->vi[3] = vi03;
	s->vi[4] = vi04;
	s->vi[5] = vi05;
	s->vi[6] = vi06;
	s->vi[7] = (int16_t)vi07;
	s->vi[8] = vi01;
	s->vi[9] = vi01;
	s->vi[10] = vi10;
}
