/* SM2 VU1 microprogram of overlay group 4120048499 (6.2 % of the city's VU1
 * work), entries 0x0f40, 0x10f8 and 0x1128, rewritten by hand for the PS Vita
 * CPU (Cortex-A9, NEON).
 *
 * Same entries and same results as the microprogram: GIF packets built in VU
 * memory, XGKICK addresses, VI registers, VF13 (batch address ring).
 *
 * What it does (read from the microcode with vusym.py, see
 * notes-4120048499.md): textured, fogged triangle strips on a horizontal
 * plane (y = 0), with guard-band clipping. 0x0f40 builds and kicks a small GS
 * setup packet at 0x39b (registers from mem[19], mem[46], mem[47]) and
 * starts a set of mem[1].x batches; 0x10f8/0x1128 process the next one
 * (VF13 = up to three batch addresses, rotated after each batch). A batch at
 * B is a GIF tag (NLOOP = n vertices) then 3 qwords per vertex, in place:
 *   in:  B+1+3k  ST (integers xy)           B+3+3k  x, z (integers xy), w flags
 *   out: B+1+3k  STQ: ((S/100 + vf06.x) q, T/100 q, q, clip w)
 *        B+2+3k  RGBA: vf12.xyz, fog = min(max(vf09.w + |vf08 - p| vf09.z, 0), 128)
 *        B+3+3k  XYZ2: p = (x/10, 0, z/10), clip = vf02..vf05 * p, q = 1/clip.w,
 *                ftoi4(clip q) with z * vf07.x (w kept)
 *   tag: PRIM, REGS (MAXI with VF01.zw).
 * Then, when mem[50].z != 0, a second pass rebuilds each vertex's clip
 * coordinates from XYZ2 ((itof4 - vf10) * vf11 * w) and looks at each
 * triangle with a vertex outside the frustum (unless its w has 0x8010 set):
 * all three outside one guard-band plane (x, y scaled by 4) -> w = 0x8010
 * (dropped); otherwise the clipper builds and kicks its own packet and sets w
 * (0x8008 or 0x8010). Each such triangle also leaves its colours and clip
 * coordinates in a scratch area at mem[20].z, and the VI registers it saves
 * at 0x3fd/0x3fe (xyz). The batch is kicked last.
 *
 * Arithmetic follows the VU's order of operations (no fused multiply-add), so
 * results are the same bits as the non-fused automatic translation
 * (HAND_FAST_RCP=1 trades the exact 1/w and fog square root for NEON
 * estimates refined twice: a few last-bit differences).
 *
 * Registers written back: VI01..VI12, VF13, VF01.xy (last vertex's ST as
 * floats; x also from the clipper), VF06.yzw (GIF tag words; z also from the
 * clipper), I, and after 0x0f40's setup VF13..VF19 as it leaves them. The
 * other VF temporaries (vf08.w, vf09.xy, vf10.w, vf12.w, vf14..vf26, ACC, Q,
 * P, CLIP, MAC) are not, except after the clipper (its translation writes
 * back everything): this program writes them before reading them, and no
 * other program reads them (to be confirmed for the whole game).
 */
#include "vu_rt.h"

#ifndef HAND_FAST_RCP
#define HAND_FAST_RCP 0
#endif

/* The clipper, 0x1698..0x1cd0 (rare: 10 of 1187 flagged triangles in the
 * captures): vu2c translation of the same microcode entered at 0x1698 and
 * stopped at its return point 0x1cd8 (VU2C_PLAY_CLAMP=1 VU2C_END=1cd8
 * vu2c.py micro-1128.bin clip10f8.c 1698). */
#pragma push_macro("vu_prog")
#undef vu_prog
#define vu_prog clip10f8
#include "clip10f8.c"
#pragma pop_macro("vu_prog")

#define QW(a) (mem + (((a) & 0x3FF) << 2))
#define LQ(a) vld1q_f32((const float*)QW(a))
#define INLINE static inline __attribute__((always_inline))
#define NMAX 344 /* a batch's packet fits in VU memory: n <= 341 */

INLINE float u2f(uint32_t u)
{
	union { uint32_t u; float f; } c = {u};
	return c.f;
}

/* Constants, in the order the vertex code reads them: each is loaded once
 * per pair of vertices with a post-incremented pointer. */
enum
{
	K_A,                    /* 0.1 twice (x, z), 0.01 twice (S, T) */
	K_C0, K_C1, K_C2, K_C3, /* clip space: vf02, vf03 * 0 (y = 0), vf04, vf05 */
	K_ST,                   /* vf06.x, 0 (added to S, T), vf07.x, 1 (XYZ2 z scale) */
	K_RO, K_RS,             /* rebuilt clip coordinates: vf10, vf11 */
	K_G,                    /* 4 twice (guard band x, y scale), FLT_MIN twice */
	K_F1,                   /* fog: vf08.x twice, vf08.z twice */
	K_F2,                   /* vf08.y^2 twice, vf09.z twice */
	K_F3,                   /* vf09.w + 0 twice, 128 twice */
	K_CO,                   /* vf12.x, vf12.y, vf12.z twice */
	K_N
};

#if defined(__arm__)
/* gcc turns the plain version into add + vld1 for each constant */
#define KQ(i) \
	({ \
		float32x4_t v_; \
		__asm__ volatile("vld1.32 {%e0-%f0}, [%1:128]!" : "=w"(v_), "+r"(kp) : "m"(*(const float(*)[4])kp)); \
		v_; \
	})
#elif !defined(HAND_CHECK_ORDER)
#define KQ(i) (kp += 4, vld1q_f32(kp - 4))
#else
#include <assert.h>
#define KQ(i) (assert(kp == k0 + 4 * (i)), kp += 4, vld1q_f32(kp - 4))
#endif
#if defined(__arm__) && !defined(__FAST_MATH__)
/* gcc only uses NEON for vcgt_f32 with -funsafe-math-optimizations (NEON
 * flushes denormals), otherwise two VFP compares: same result here */
#define VCGT(a, b) \
	({ \
		uint32x2_t r_; \
		__asm__("vcgt.f32 %P0, %P1, %P2" : "=w"(r_) : "w"(a), "w"(b)); \
		r_; \
	})
#else
#define VCGT(a, b) vcgt_f32(a, b)
#endif
#define VCLT(a, b) VCGT(b, a)
#define FOR(j) _Pragma("GCC unroll 2") for(int j = 0; j < NV; j++)
#define LO vget_low_f32
#define HI vget_high_f32
/* by lane j of a pair (j is a constant once the loops are unrolled) */
#define MULQL(a, v, j) ((j) ? vmulq_lane_f32(a, v, 1) : vmulq_lane_f32(a, v, 0))
#define MULL(a, v, j) ((j) ? vmul_lane_f32(a, v, 1) : vmul_lane_f32(a, v, 0))
/* judgement word per vertex: bit 31 outside the frustum (|x|, |y| or |z| >
 * |w|), bits 30..25 outside each guard-band plane (x, y scaled by 4) */
#define G_OUT 0x80000000u
#define G_PLANES 0x7E000000u

/* NV consecutive vertices (2, or 1 for the last one) of the batch at buf
 * (B+1+3k). Also keeps, for the triangle pass, each vertex's rebuilt clip
 * coordinates (cb, w lane not set) and judgements (gb); stl: the last
 * vertex's input ST as floats (VF01.xy). */
INLINE void vertices(uint32_t* buf, float* cb, uint32_t* gb, const float* k0, float32x2_t* stl, const int NV)
{
	const float* kp = k0;
	__asm__ volatile("" : "+r"(kp)); /* reload the constants for each pair */

	/* p = (x/10, 0, z/10), ST / 100 */
	float32x4_t k = KQ(K_A), k2;
	float32x2_t xz[2], st[2], sf[2];
	FOR(j)
	{
		xz[j] = vmul_f32(vcvt_f32_s32(vld1_s32((const int32_t*)buf + 12 * j + 8)), LO(k));
		sf[j] = vcvt_f32_s32(vld1_s32((const int32_t*)buf + 12 * j));
		st[j] = vmul_f32(sf[j], HI(k));
	}
	*stl = sf[NV - 1];

	/* clip space: ((vf02 x + vf03 0) + vf04 z) + vf05, then q = 1/w */
	float32x4_t cl[2], rc[2];
	k = KQ(K_C0);
	FOR(j) cl[j] = vmulq_lane_f32(k, xz[j], 0);
	k = KQ(K_C1);
	FOR(j) cl[j] = vaddq_f32(cl[j], k);
	k = KQ(K_C2);
	FOR(j) cl[j] = vmlaq_lane_f32(cl[j], k, xz[j], 1);
	k = KQ(K_C3);
	FOR(j) cl[j] = vaddq_f32(cl[j], k);
	const float32x2_t w = vtrn_f32(HI(cl[0]), HI(cl[NV - 1])).val[1];
	float32x2_t q;
#if HAND_FAST_RCP
	q = vrecpe_f32(w);
	q = vmul_f32(q, vrecps_f32(w, q));
	q = vmul_f32(q, vrecps_f32(w, q));
#else
	q = vdup_n_f32(1.0f / vget_lane_f32(w, 0));
	if(NV == 2) q = vset_lane_f32(1.0f / vget_lane_f32(w, 1), q, 1);
#endif

	/* STQ = ((S/100 + vf06.x) q, T/100 q, q, w); XYZ2 = ftoi4(clip q, z
	 * times vf07.x), w kept */
	k = KQ(K_ST);
	const float32x2x2_t qw = vzip_f32(q, w);
	int32x4_t xi[2];
	FOR(j)
	{
		st[j] = MULL(vadd_f32(st[j], LO(k)), q, j);
		vst1q_f32((float*)buf + 12 * j, vcombine_f32(st[j], qw.val[j]));
		float32x4_t v = MULQL(cl[j], q, j);
		xi[j] = vcvtq_n_s32_f32(vcombine_f32(LO(v), vmul_f32(HI(v), HI(k))), 4);
		vst1_s32((int32_t*)buf + 12 * j + 8, vget_low_s32(xi[j]));
		vst1_lane_s32((int32_t*)buf + 12 * j + 10, vget_high_s32(xi[j]), 0);
	}

	/* clip coordinates as the triangle pass rebuilds them from XYZ2:
	 * ((itof4(xyz) - vf10) vf11) w */
	k = KQ(K_RO), k2 = KQ(K_RS);
	FOR(j)
	{
		rc[j] = vmulq_f32(vsubq_f32(vcvtq_n_f32_s32(xi[j], 4), k), k2);
		rc[j] = MULQL(rc[j], w, j);
		vst1q_f32(cb + 4 * j, rc[j]);
	}
	const float32x4x2_t t = vtrnq_f32(rc[0], rc[NV - 1]); /* (x0 x1 z0 z1) (y0 y1 . .) */
	const float32x2_t cx = LO(t.val[0]), cz = HI(t.val[0]), cy = LO(t.val[1]);
	k = KQ(K_G);
	const float32x2_t wa = vabs_f32(w), wn = vneg_f32(wa), fmin = HI(k);
	const float32x2_t gx = vmul_f32(cx, LO(k)), gy = vmul_f32(cy, LO(k));
	uint32x2_t g = vorr_u32(vorr_u32(vcagt_f32(cx, w), vcagt_f32(cy, w)), vcagt_f32(cz, w));
	g = vsri_n_u32(g, VCLT(cz, wn), 1);
	g = vsri_n_u32(g, VCGT(cz, wa), 2);
	g = vsri_n_u32(g, VCLT(gy, wn), 3);
	g = vsri_n_u32(g, VCGT(gy, wa), 4);
	g = vsri_n_u32(g, VCLT(gx, wn), 5);
	g = vsri_n_u32(g, VCGT(gx, wa), 6);
	if(NV == 2) vst1_u32(gb, g);
	else vst1_lane_u32(gb, g, 0);

	/* fog: P = ELENG(vf08 - p) = sqrt(dx^2 + (dy^2 + dz^2)), RGBA w =
	 * ftoi0(min(max((vf09.w + 0) + P vf09.z, 0), 128)) */
	const float32x2x2_t p2 = vtrn_f32(xz[0], xz[NV - 1]); /* x0 x1, z0 z1 */
	k = KQ(K_F1), k2 = KQ(K_F2);
	const float32x2_t dx = vsub_f32(LO(k), p2.val[0]), dz = vsub_f32(HI(k), p2.val[1]);
	float32x2_t a = vadd_f32(vmul_f32(dx, dx), vadd_f32(LO(k2), vmul_f32(dz, dz)));
	float32x2_t P;
#if HAND_FAST_RCP
	a = vmax_f32(a, fmin);
	float32x2_t r = vrsqrte_f32(a);
	r = vmul_f32(r, vrsqrts_f32(vmul_f32(a, r), r));
	r = vmul_f32(r, vrsqrts_f32(vmul_f32(a, r), r));
	P = vmul_f32(a, r);
#else
	(void)fmin;
	P = vdup_n_f32(__builtin_sqrtf(vget_lane_f32(a, 0)));
	if(NV == 2) P = vset_lane_f32(__builtin_sqrtf(vget_lane_f32(a, 1)), P, 1);
#endif
	k = KQ(K_F3);
	float32x2_t f = vmla_f32(LO(k), P, HI(k2));
	f = vmin_f32(vmax_f32(f, vdup_n_f32(0.0f)), HI(k));
	k = KQ(K_CO);
	const int32x2x2_t rz = vzip_s32(vreinterpret_s32_f32(HI(k)), vcvt_s32_f32(f));
	FOR(j) vst1q_s32((int32_t*)buf + 12 * j + 4, vcombine_s32(vreinterpret_s32_f32(LO(k)), rz.val[j]));
}

/* hand state: VI registers, VF01, VF06, I */
typedef struct
{
	int32_t vi[16];
	float32x4_t vf1, vf6;
	float i;
} hstate;

/* a rebuilt clip vector, with its w (the STQ w) */
INLINE float32x4_t rclip(const uint32_t* mem, int32_t b, int32_t k, const float* cbuf)
{
	return vld1q_lane_f32((const float*)QW(b + 1 + 3 * k) + 3, vld1q_f32(cbuf + 4 * k), 3);
}

/* a flagged triangle's stores (0x15a8..0x1608): colours as floats and clip
 * coordinates, at the scratch area mem[20].z */
static void scratch(uint32_t* mem, int32_t b, int32_t k, const float* cbuf)
{
	const int32_t sb = QW(20)[2] & 0xFFFF;
	vst1q_f32((float*)QW(sb + 5), rclip(mem, b, k - 1, cbuf));
	vst1q_f32((float*)QW(sb + 2), rclip(mem, b, k - 2, cbuf));
	vst1q_f32((float*)QW(sb + 4), vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k - 3))));
	vst1q_f32((float*)QW(sb + 1), vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k - 6))));
	vst1q_f32((float*)QW(sb + 7), vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k))));
	vst1q_f32((float*)QW(sb + 8), rclip(mem, b, k, cbuf));
}

/* a flagged triangle that is not trivially rejected: the registers the
 * microcode has at 0x1698, then the clipper. Returns its VI01 (the new w). */
static __attribute__((noinline)) int32_t clipper(vu_state* s, uint32_t* mem, hstate* h, int32_t b, int32_t n, int32_t k,
                                                 const float* cbuf)
{
	scratch(mem, b, k, cbuf);
	const float32x4_t g = {4.0f, 4.0f, 1.0f, 1.0f};
	float32x4_t stq[3], rc[3];
	for(int j = 0; j < 3; j++)
	{
		float32x4_t v = LQ(b + 1 + 3 * (k - 2 + j));
		stq[j] = vsetq_lane_f32(vgetq_lane_f32(v, 3), vmulq_f32(vu_clampf(v), vu_clampf(BCW(v))), 3);
		rc[j] = rclip(mem, b, k - 2 + j, cbuf);
	}
	s->vf[19] = stq[0], s->vf[14] = stq[1], s->vf[16] = stq[2];
	s->vf[18] = rc[0], s->vf[15] = rc[1], s->vf[17] = rc[2];
	s->vf[22] = vmulq_f32(vu_clampf(rc[0]), g), s->vf[21] = vmulq_f32(vu_clampf(rc[1]), g);
	s->vf[24] = vmulq_f32(vu_clampf(rc[2]), g);
	s->vf[23] = LQ(b + 2 + 3 * k);
	s->vf[20] = vcvtq_f32_s32(vreinterpretq_s32_f32(s->vf[23]));
	s->vf[25] = vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k - 6)));
	s->vf[26] = vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k - 3)));
	s->vf[1] = h->vf1, s->vf[6] = h->vf6, s->i = 4.0f;
	for(int r = 2; r <= 5; r++) s->vi[r] = h->vi[r];
	s->vi[1] = 0, s->vi[6] = (int16_t)b, s->vi[7] = (int16_t)(b + 1 + 3 * n), s->vi[8] = (int16_t)(b + 1 + 3 * k);
	s->vi[9] = 0, s->vi[10] = (int16_t)(QW(20)[2] & 0xFFFF), s->vi[11] = h->vi[11], s->vi[12] = h->vi[12];
	clip10f8(s, mem, 0x1698);
	h->vf1 = s->vf[1], h->vf6 = s->vf[6], h->i = s->i;
	h->vi[10] = s->vi[10], h->vi[11] = s->vi[11], h->vi[12] = s->vi[12];
	return (int16_t)s->vi[1];
}

/* one batch, at B = VI06 (0x1128..0x1d38) */
static void batch(vu_state* s, uint32_t* mem, hstate* h)
{
	const int32_t b = h->vi[6];
	float32x4_t K[K_N] __attribute__((aligned(16)));
	const float32x4_t vf8 = s->vf[8], vf9 = s->vf[9], vf12 = s->vf[12];
	const float fy = vgetq_lane_f32(vf8, 1) * vgetq_lane_f32(vf8, 1), fw = vgetq_lane_f32(vf9, 3) + 0.0f;
	K[K_A] = (float32x4_t){u2f(0x3dcccccd), u2f(0x3dcccccd), u2f(0x3c23d70a), u2f(0x3c23d70a)};
	K[K_C0] = s->vf[2], K[K_C1] = vmulq_n_f32(vu_clampf(s->vf[3]), 0.0f), K[K_C2] = s->vf[4], K[K_C3] = s->vf[5];
	K[K_ST] = (float32x4_t){vgetq_lane_f32(h->vf6, 0), 0.0f, vgetq_lane_f32(s->vf[7], 0), 1.0f};
	K[K_RO] = s->vf[10], K[K_RS] = s->vf[11];
	K[K_G] = (float32x4_t){4.0f, 4.0f, 1.17549435e-38f, 1.17549435e-38f};
	K[K_F1] = vcombine_f32(vdup_lane_f32(LO(vf8), 0), vdup_lane_f32(HI(vf8), 0));
	K[K_F2] = (float32x4_t){fy, fy, vgetq_lane_f32(vf9, 2), vgetq_lane_f32(vf9, 2)};
	K[K_F3] = (float32x4_t){fw, fw, 128.0f, 128.0f};
	K[K_CO] = vcombine_f32(LO(vf12), vdup_lane_f32(HI(vf12), 0));
	const float* kt = (const float*)K;

	int32_t n = QW(b)[0] & 0x7FFF;
	/* n >= 3: the microcode's loops need it (fewer would run 65536 times).
	 * Assumes the batch does not wrap around the end of VU memory (always so
	 * far: n <= 82) */
	if(n > NMAX) n = NMAX;
	float cbuf[4 * NMAX] __attribute__((aligned(16)));
	uint32_t gbuf[NMAX];
	uint32_t *vb = QW(b + 1), *ve = vb + 12 * n, *gb = gbuf;
	float* cb = cbuf;
	float32x2_t stl = vdup_n_f32(0.0f);
	for(; vb + 24 <= ve; vb += 24, cb += 8, gb += 2) vertices(vb, cb, gb, kt, &stl, 2);
	if(vb < ve) vertices(vb, cb, gb, kt, &stl, 1);
	h->vf1 = vcombine_f32(stl, HI(h->vf1));
	h->vi[7] = (int16_t)(b + 1 + 3 * n);

	/* GIF tag yzw = VF06.yzw: PRIM (MAXI with vf00.y), REGS (MAXI with
	 * VF01.zw) */
	const uint32x4_t regs = vreinterpretq_u32_f32(vu_max(h->vf1, vdupq_n_f32(u2f(0x512))));
	h->vf6 = vreinterpretq_f32_u32(vcombine_u32(vset_lane_u32(0x30024000, vget_low_u32(vreinterpretq_u32_f32(h->vf6)), 1),
	                                             vget_high_u32(regs)));
	QW(b)[1] = 0x30024000, QW(b)[2] = vgetq_lane_u32(regs, 2), QW(b)[3] = vgetq_lane_u32(regs, 3);
	h->i = u2f(0x512);
	h->vi[1] = (int16_t)(QW(50)[2] & 0xFFFF);
	if(h->vi[1] == 0)
	{
		h->vi[8] = (int16_t)(2 * n);
		s->kicks[s->nkick++ & 63] = (uint32_t)b & 0xFFFF;
		return;
	}

	/* triangle pass (0x1458..0x1d28): triangles with a vertex outside the
	 * frustum, trivial reject against the guard band or clipper */
	uint32_t* xw = QW(b + 3 + 3 * 2) + 3;
	const uint32_t* gk = gbuf + 2;
	int32_t last = -1, rej = 0, vi01 = 0, vi09 = 0;
	for(int32_t k = 2; k < n; k++, xw += 12, gk++)
	{
		const uint32_t wk = *xw & 0x8010;
		vi01 = 0x8010, vi09 = wk;
		if(wk == 0x8010) continue;
		vi01 = 0;
		const uint32_t ga = gk[-2], gb2 = gk[-1], gc = gk[0];
		if(!((ga | gb2 | gc) & G_OUT)) continue;
		vi09 = 0, last = k;
		if(ga & gb2 & gc & G_PLANES)
		{
			*xw = 0x8010;
			vi01 = 0x8010, rej = 1;
			continue;
		}
		rej = 0;
		vi01 = clipper(s, mem, h, b, n, k, cbuf);
		*xw = (uint32_t)vi01 & 0xFFFF;
	}
	h->vi[1] = (int16_t)vi01, h->vi[9] = (int16_t)vi09;
	h->vi[8] = (int16_t)(b + 1 + 3 * n);
	if(last >= 0)
	{
		if(rej)
		{
			/* only the last rejected triangle's stores remain (a clipped
			 * one rewrites the same words at the same address) */
			scratch(mem, b, last, cbuf);
			h->vi[10] = (int16_t)(QW(20)[2] & 0xFFFF);
			h->i = 4.0f;
		}
		/* VI registers saved by the last flagged triangle (ISW xyz) */
		uint32_t* st = QW(0x3fd);
		st[0] = (uint32_t)h->vi[5] & 0xFFFF, st[1] = (uint32_t)h->vi[3] & 0xFFFF, st[2] = (uint32_t)h->vi[4] & 0xFFFF;
		st[4] = (uint32_t)h->vi[2] & 0xFFFF, st[5] = (uint32_t)(b + 1 + 3 * last) & 0xFFFF;
		st[6] = (uint32_t)(b + 1 + 3 * n) & 0xFFFF;
	}
	s->kicks[s->nkick++ & 63] = (uint32_t)b & 0xFFFF;
}

/* 0x0f60..0x10c0: GS setup packet at 0x39b (8 qwords), kicked after two
 * kicks of 0x13; VF13 = batch addresses */
static void setup(vu_state* s, uint32_t* mem, hstate* h, float32x4_t* vf13)
{
	const uint32_t *m19 = QW(19), *m46 = QW(46), *m47 = QW(47);
	uint32_t* o = QW(0x39b);
	s->kicks[s->nkick++ & 63] = 0x13;
	s->kicks[s->nkick++ & 63] = 0x13;
	o[4] = 0x58, o[5] = 0, o[6] = 0x1b;
	o[8] = m46[0], o[9] = m46[1], o[10] = 6, o[11] = 6;
	o[12] = m46[2], o[13] = m46[3], o[14] = 0x14;
	o[16] = m47[0], o[17] = m47[1], o[18] = 0x34, o[19] = 0x34;
	o[20] = m47[2], o[21] = m47[3], o[22] = 0x36;
	o[24] = 4, o[25] = 0, o[26] = 8;
	o[28] = 0x44, o[29] = 0, o[30] = 0x42;
	o[32] = 0x50000, o[33] = 0, o[34] = 0x47;
	o[0] = 0xFFFF8008, o[1] = m19[1], o[2] = m19[2], o[3] = m19[3];
	/* registers as the code leaves them */
	h->vf6 = vreinterpretq_f32_u32(vsetq_lane_u32(m46[3], vsetq_lane_u32(m46[2], vreinterpretq_u32_f32(h->vf6), 1), 2));
	s->vf[14] = LQ(47);
	s->vf[15] = vreinterpretq_f32_u32((uint32x4_t){m47[2], m47[3], 0x36, vgetq_lane_u32(vreinterpretq_u32_f32(s->vf[15]), 3)});
	s->vf[16] = vld1q_f32((const float*)o);
	s->vf[17] = vreinterpretq_f32_u32((uint32x4_t){4, 0, 8, vgetq_lane_u32(vreinterpretq_u32_f32(s->vf[17]), 3)});
	s->vf[18] = vreinterpretq_f32_u32((uint32x4_t){m46[2], m46[3], 0x14, vgetq_lane_u32(vreinterpretq_u32_f32(s->vf[18]), 3)});
	s->vf[19] = vreinterpretq_f32_u32((uint32x4_t){0x44, 0, 0x42, vgetq_lane_u32(vreinterpretq_u32_f32(s->vf[19]), 3)});
	*vf13 = LQ(0);
	h->i = u2f(0x50000);
	h->vi[6] = (int16_t)(3 - h->vi[3]);
	h->vi[5] = h->vi[6] >= 0 ? h->vi[3] : 3;
	s->kicks[s->nkick++ & 63] = 0x39b;
	h->vi[1] = 1, h->vi[7] = 6, h->vi[8] = 0x34;
}

void vu_prog(vu_state* s, uint32_t* mem, uint32_t entry)
{
	hstate h;
	for(int r = 1; r <= 12; r++) h.vi[r] = s->vi[r];
	h.vf1 = s->vf[1], h.vf6 = s->vf[6], h.i = s->i;
	float32x4_t vf13 = s->vf[13];
#define VI01 h.vi[1]
#define VI03 h.vi[3]
#define VI04 h.vi[4]
#define VI05 h.vi[5]
	switch(entry)
	{
	case 0x0f40:
		VI03 = (int16_t)(QW(1)[0] & 0xFFFF);
		VI04 = 1;
		goto init;
	case 0x10f8: goto next;
	case 0x1128: goto run;
	default: return;
	}
again:
	VI04 = 0;
init:
	setup(s, mem, &h, &vf13);
	if(VI04 != 1) goto out; /* ends at 0x10e8 */
next:
	VI05 = (int16_t)(VI05 - 1);
	if(VI05 == 0) goto out; /* ends at 0x1118 */
run:
	h.vi[6] = (int16_t)(vgetq_lane_u32(vreinterpretq_u32_f32(vf13), 0) & 0xFFFF);
	vf13 = vextq_f32(vf13, vf13, 1); /* mr32: (y, z, w, x) */
	batch(s, mem, &h);
	if(VI05 > 0) goto out; /* ends at 0x10e8 */
	VI01 = 1;
	if(VI03 == 1)
	{
		VI01 = 0x13;
		s->kicks[s->nkick++ & 63] = 0x13;
		s->kicks[s->nkick++ & 63] = 0x13;
	}
	VI03 = (int16_t)(VI03 - 3);
	if(VI03 > 0) goto again;
out:
	s->vf[13] = vf13;
	s->vf[1] = h.vf1, s->vf[6] = h.vf6, s->i = h.i;
	for(int r = 1; r <= 12; r++) s->vi[r] = h.vi[r];
#undef VI01
#undef VI03
#undef VI04
#undef VI05
}
