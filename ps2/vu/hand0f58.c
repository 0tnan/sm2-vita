/* SM2 VU1 microprogram of overlay group 4118736755 (6.8 % of the city's VU1
 * work), entries 0x0ed8, 0x0f58 and 0x0f88, rewritten by hand for the PS Vita
 * CPU (Cortex-A9, NEON).
 *
 * Same entries and same results as the microprogram: GIF packets built in VU
 * memory, XGKICK addresses, VI registers, VF14 (batch address ring).
 *
 * What it does (read from the microcode with vusym.py, see
 * notes-4118736755.md): fogged, flat-coloured triangle strips on the ground
 * plane, with guard-band clipping. Batches as in group 1584403315 (0x0338):
 * VF14 = up to three batch addresses, rotated after each batch; 0x0ed8 starts
 * a set of mem[1].x batches, 0x0f58/0x0f88 process the next one. A batch at B
 * is a GIF tag (NLOOP = n vertices) then 3 qwords per vertex, filled in place:
 *   in:  B+1+3k  ST (floats, left as is)   B+3+3k  w = ADC/flags (low 16 bits)
 *        P+k     position (integers x, z)  with P = B + 1 + mem[1].y
 *   out: P+k     position as floats: (x/2, -0.2, z/2, w kept)
 *        B+2+3k  RGBA: colour = min((vf03 f + vf06 f) + vf06, 255), alpha =
 *                vf07.w, fog f = min(max((|p - vf05| - vf04.z) vf04.w, 0), 1)
 *                vf04.y + vf04.x (the distance's z term weighted by vf02.x)
 *        B+3+3k  XYZ2: clip = vf10..vf13 * p, s = vf09 clip.w + vf08 clip,
 *                ftoi4(s / s.w), w = input | 0x8008 (ADC: not drawn) when one
 *                of this vertex and the two before is outside the frustum
 *   tag: PRIM/REGS words, tag w = OR of the flags.
 * When a flag is set, after the kick, a second pass looks at each flagged
 * triangle: all three vertices outside one guard-band plane (x, y scaled by
 * 4) -> w = 0x8010 (dropped); otherwise the clipper builds and kicks its own
 * packet and sets w (0x8008 or 0x8010). Each such triangle also leaves its
 * colours and clip coordinates in a scratch area at mem[20].z, and the VI
 * registers it saves at 0x3fd/0x3fe.
 *
 * Arithmetic follows the VU's order of operations (no fused multiply-add), so
 * results are the same bits as the non-fused automatic translation
 * (HAND_FAST_RCP=1 trades the exact 1/w and fog square root for NEON
 * estimates refined twice: a few last-bit differences).
 *
 * Registers written back: VI01..VI12, VF14, VF01.x, VF02.yzw (GIF tag words;
 * z also from the clipper), I. The other VF temporaries (vf03.w, vf05.w,
 * vf06.w, vf07.xyz, vf15..vf26, ACC, Q, CLIP, MAC) are not, except after the
 * clipper (its translation writes back everything): this program writes them
 * before reading them, and no other program reads them (to be confirmed for
 * the whole game).
 */
#include "vu_rt.h"

#ifndef HAND_FAST_RCP
#define HAND_FAST_RCP 0
#endif

/* The clipper, 0x1938..0x1ef8 (rare: 4 % of the flagged triangles in 0x0f58,
 * 18 % in 0x0ed8): vu2c translation of the same microcode entered at 0x1938
 * (VU2C_PLAY_CLAMP=1 vu2c.py micro-0f58.bin clip0f58.c 1938). Its final
 * JR VI11 (0x1710) is not one of its own return points, so it returns. */
#pragma push_macro("vu_prog")
#undef vu_prog
#define vu_prog clip0f58
#include "clip0f58.c"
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
	K_E,                    /* 1/2, 1/2, y, y: position scale, constant y (MINI(0, -0.2)) */
	K_C0, K_C1, K_C2, K_C3, /* clip space: vf10, vf11 * y, vf12, vf13 */
	K_X,                    /* 0x8008 twice (ADC flags), 4 twice (guard band x, y scale) */
	K_S0, K_S1,             /* screen: vf09 (by clip w), vf08 */
	K_FE,                   /* fog: vf05.x twice, vf05.z twice */
	K_FD,                   /* (y - vf05.y)^2 twice, vf02.x twice */
	K_FR,                   /* vf04.z twice, vf04.w twice */
	K_FS,                   /* vf04.y twice, vf04.x twice */
	K_CA, K_CB,             /* colour: vf03, vf06 (w = 0: RGBA w lane ftoi0(0) | alpha) */
	K_CM,                   /* 255 */
	K_AL,                   /* (0, 0, 0, alpha = vf07.w) */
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
#define MULL(a, v, j) ((j) ? vmulq_lane_f32(a, v, 1) : vmulq_lane_f32(a, v, 0))
#define MLAL(c, a, v, j) ((j) ? vmlaq_lane_f32(c, a, v, 1) : vmlaq_lane_f32(c, a, v, 0))

/* NV consecutive vertices (2, or 1 for the last one) of the batch at buf
 * (B+1+3k), positions at pos (P+k). Also keeps, for the triangle pass, each
 * vertex's clip coordinates (cb) and guard-band judgements (gb: bits 31..26,
 * one per plane). win: outside-the-frustum masks of the two vertices before;
 * fl: flags of the last two vertices; facc: OR of the flags; arg: the fog's
 * squared distance (lane 1 = last vertex). */
INLINE void vertices(uint32_t* buf, uint32_t* pos, float* cb, uint32_t* gb, const float* k0, uint32x2_t* win,
                     uint32x2_t* fl, uint32x2_t* facc, float32x2_t* arg, const int NV)
{
	const float* kp = k0;
	__asm__ volatile("" : "+r"(kp)); /* reload the constants for each pair */

	/* positions, by component (vld4: x0 x1 / y0 y1 / z0 z1 / w0 w1),
	 * written back as floats (x/2, y, z/2, w kept) */
	int32x2x4_t ip = NV == 2 ? vld4_s32((const int32_t*)pos) : vld4_dup_s32((const int32_t*)pos);
	float32x4_t k = KQ(K_E), k2;
	const float32x2_t px = vmul_f32(vcvt_f32_s32(ip.val[0]), LO(k));
	const float32x2_t pz = vmul_f32(vcvt_f32_s32(ip.val[1]), LO(k));
	float32x2x4_t po = {{px, HI(k), pz, vreinterpret_f32_s32(ip.val[3])}};
	if(NV == 2) vst4_f32((float*)pos, po);
	else vst4_lane_f32((float*)pos, po, 0);

	/* clip space: ((vf10 x + vf11 y) + vf12 z) + vf13 */
	float32x4_t cl[2], sc[2];
	k = KQ(K_C0);
	FOR(j) cl[j] = MULL(k, px, j);
	k = KQ(K_C1);
	FOR(j) cl[j] = vaddq_f32(cl[j], k);
	k = KQ(K_C2);
	FOR(j) cl[j] = MLAL(cl[j], k, pz, j);
	k = KQ(K_C3);
	FOR(j)
	{
		cl[j] = vaddq_f32(cl[j], k);
		vst1q_f32(cb + 4 * j, cl[j]);
	}

	/* CLIPW judgements, by component: outside the frustum (|x|, |y| or
	 * |z| > |w|), and against each guard-band plane (x, y scaled by 4) */
	const float32x4x2_t t = vtrnq_f32(cl[0], cl[NV - 1]); /* (x0 x1 z0 z1) (y0 y1 w0 w1) */
	const float32x2_t cx = LO(t.val[0]), cz = HI(t.val[0]), cy = LO(t.val[1]), cw = HI(t.val[1]);
	const uint32x2_t out = vorr_u32(vorr_u32(vcagt_f32(cx, cw), vcagt_f32(cy, cw)), vcagt_f32(cz, cw));
	k = KQ(K_X);
	const float32x2_t wa = vabs_f32(cw), wn = vneg_f32(wa);
	const float32x2_t gx = vmul_f32(cx, HI(k)), gy = vmul_f32(cy, HI(k));
	uint32x2_t g = VCLT(cz, wn);
	g = vsri_n_u32(g, VCGT(cz, wa), 1);
	g = vsri_n_u32(g, VCLT(gy, wn), 2);
	g = vsri_n_u32(g, VCGT(gy, wa), 3);
	g = vsri_n_u32(g, VCLT(gx, wn), 4);
	g = vsri_n_u32(g, VCGT(gx, wa), 5);
	if(NV == 2) vst1_u32(gb, g);
	else vst1_lane_u32(gb, g, 0);

	/* ADC flags (FCAND 0x3ffff: this vertex or one of the two before is
	 * outside); with NV = 1, lane 1 is a subset of lane 0 */
	uint32x2_t f = vorr_u32(vorr_u32(out, *win), vext_u32(*win, out, 1));
	*win = NV == 2 ? out : vext_u32(*win, out, 1);
	f = vand_u32(f, vreinterpret_u32_f32(LO(k)));
	*facc = vorr_u32(*facc, f);
	*fl = NV == 2 ? f : vext_u32(*fl, f, 1);
	/* XYZ2 w = MFIR(input w | flags): the low 16 bits, sign-extended */
	uint32x2_t wi = vld1_dup_u32(buf + 11);
	if(NV == 2) wi = vld1_lane_u32(buf + 23, wi, 1);
	int32x2_t wv = vreinterpret_s32_u32(vorr_u32(wi, f));
	wv = vshr_n_s32(vshl_n_s32(wv, 16), 16);

	/* screen: vf09 clip.w + vf08 clip, then XYZ2 = ftoi4(s / s.w) */
	k = KQ(K_S0);
	FOR(j) sc[j] = vmulq_lane_f32(k, HI(cl[j]), 1);
	k = KQ(K_S1);
	FOR(j) sc[j] = vmlaq_f32(sc[j], k, cl[j]);
	const float32x2_t w = vtrn_f32(HI(sc[0]), HI(sc[NV - 1])).val[1];
	float32x2_t q;
#if HAND_FAST_RCP
	q = vrecpe_f32(w);
	q = vmul_f32(q, vrecps_f32(w, q));
	q = vmul_f32(q, vrecps_f32(w, q));
#else
	q = vdup_n_f32(1.0f / vget_lane_f32(w, 0));
	if(NV == 2) q = vset_lane_f32(1.0f / vget_lane_f32(w, 1), q, 1);
#endif
	int32x4_t xi[2];
	FOR(j) xi[j] = vcvtq_n_s32_f32(MULL(sc[j], q, j), 4);
	FOR(j)
	{
		vst1_s32((int32_t*)buf + 12 * j + 8, vget_low_s32(xi[j]));
		vst1_lane_s32((int32_t*)buf + 12 * j + 10, vget_high_s32(xi[j]), 0);
		if(j) vst1_lane_s32((int32_t*)buf + 12 * j + 11, wv, 1);
		else vst1_lane_s32((int32_t*)buf + 12 * j + 11, wv, 0);
	}

	/* fog: d = p - vf05, sqrt((dx^2 + dy^2) + vf02.x dz^2) */
	k = KQ(K_FE), k2 = KQ(K_FD);
	const float32x2_t dx = vsub_f32(px, LO(k)), dz = vsub_f32(pz, HI(k));
	float32x2_t a = vadd_f32(vmul_f32(dx, dx), LO(k2));
	a = vmla_f32(a, HI(k2), vmul_f32(dz, dz));
	*arg = a;
	a = vabs_f32(a);
	float32x2_t fo;
#if HAND_FAST_RCP
	a = vmax_f32(a, vdup_n_f32(1.17549435e-38f));
	float32x2_t r = vrsqrte_f32(a);
	r = vmul_f32(r, vrsqrts_f32(vmul_f32(a, r), r));
	r = vmul_f32(r, vrsqrts_f32(vmul_f32(a, r), r));
	fo = vmul_f32(a, r);
#else
	fo = vdup_n_f32(__builtin_sqrtf(vget_lane_f32(a, 0)));
	if(NV == 2) fo = vset_lane_f32(__builtin_sqrtf(vget_lane_f32(a, 1)), fo, 1);
#endif
	k = KQ(K_FR), k2 = KQ(K_FS);
	fo = vmul_f32(vsub_f32(fo, LO(k)), HI(k));
	fo = vmin_f32(vmax_f32(fo, vdup_n_f32(0.0f)), vdup_n_f32(1.0f));
	fo = vadd_f32(vmul_f32(fo, LO(k2)), HI(k2));

	/* colour: ftoi0(min((vf03 f + vf06 f) + vf06, 255)), alpha vf07.w */
	k = KQ(K_CA), k2 = KQ(K_CB);
	float32x4_t c[2];
	FOR(j) c[j] = MULL(k, fo, j);
	FOR(j) c[j] = MLAL(c[j], k2, fo, j);
	FOR(j) c[j] = vaddq_f32(c[j], k2);
	k = KQ(K_CM);
	FOR(j) c[j] = vminq_f32(c[j], k);
	k = KQ(K_AL);
	FOR(j) vst1q_s32((int32_t*)buf + 12 * j + 4, vorrq_s32(vcvtq_s32_f32(c[j]), vreinterpretq_s32_f32(k)));
}

/* hand state: VI registers, VF01, VF02, I */
typedef struct
{
	int32_t vi[16];
	float32x4_t vf1, vf2;
	float i;
} hstate;

/* subroutine 0x1810's stores for triangle (k-2, k-1, k): colours as floats
 * and clip coordinates, at the scratch area mem[20].z */
static void scratch(uint32_t* mem, int32_t b, int32_t k, const float* cbuf)
{
	const int32_t sb = QW(20)[2] & 0xFFFF;
	const float* c = cbuf + 4 * (k - 2);
	vst1q_f32((float*)QW(sb + 7), vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k))));
	vst1q_f32((float*)QW(sb + 1), vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k - 6))));
	vst1q_f32((float*)QW(sb + 4), vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k - 3))));
	vst1q_f32((float*)QW(sb + 2), vld1q_f32(c));
	vst1q_f32((float*)QW(sb + 5), vld1q_f32(c + 4));
	vst1q_f32((float*)QW(sb + 8), vld1q_f32(c + 8));
}

/* a flagged triangle that is not trivially rejected: the registers the
 * microcode has at 0x1938, then the clipper. Returns its VI12. */
static __attribute__((noinline)) int32_t clipper(vu_state* s, uint32_t* mem, hstate* h, int32_t b, int32_t p, int32_t n,
                                                 int32_t k, const float* cbuf)
{
	scratch(mem, b, k, cbuf);
	const float* c = cbuf + 4 * (k - 2);
	const float32x4_t g = {4.0f, 4.0f, 1.0f, 1.0f};
	for(int j = 0; j < 3; j++)
	{
		float32x4_t st = LQ(b + 1 + 3 * (k - 2 + j)), cj = vld1q_f32(c + 4 * j);
		s->vf[17 + j] = vsetq_lane_f32(vgetq_lane_f32(st, 3), vmulq_f32(vu_clampf(st), vu_clampf(BCW(st))), 3);
		s->vf[23 + j] = cj;
	}
	s->vf[20] = vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k - 6)));
	s->vf[21] = vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * k - 3)));
	s->vf[22] = vmulq_f32(vu_clampf(s->vf[23]), g);
	s->vf[16] = vmulq_f32(vu_clampf(s->vf[24]), g);
	s->vf[26] = vmulq_f32(vu_clampf(s->vf[25]), g);
	s->vf[7] = vsetq_lane_f32(vgetq_lane_f32(s->vf[7], 3), LQ(p + k - 2), 3);
	s->vf[15] = vsetq_lane_f32(vgetq_lane_f32(s->vf[15], 3), LQ(p + k - 1), 3);
	s->vf[1] = h->vf1, s->vf[2] = h->vf2, s->i = 4.0f;
	s->vi[1] = 0, s->vi[2] = (int16_t)(QW(20)[2] & 0xFFFF), s->vi[3] = h->vi[3], s->vi[4] = h->vi[4];
	s->vi[5] = 0x3fd, s->vi[6] = (int16_t)0x8008, s->vi[7] = (int16_t)0x8038;
	s->vi[8] = (int16_t)(b + 1 + 3 * k), s->vi[9] = (int16_t)(b + 1 + 3 * n), s->vi[10] = (int16_t)(p + k);
	s->vi[11] = 0x1710 / 8;
	clip0f58(s, mem, 0x1938);
	h->vf1 = s->vf[1], h->vf2 = s->vf[2], h->i = s->i;
	return (int16_t)s->vi[12];
}

/* one batch, at B = VI05 (0x0f88..0x1780, with the kick) */
static void batch(vu_state* s, uint32_t* mem, hstate* h)
{
	const int32_t b = h->vi[5];
	float32x4_t K[K_N] __attribute__((aligned(16)));
	const float y = u2f(0xbe4ccccd); /* MINI(vf00.y, I = -0.2) */
	const float32x4_t vf4 = s->vf[4], vf5 = s->vf[5];
	const float dy = y - vgetq_lane_f32(vf5, 1), dyy = dy * dy, d2 = vgetq_lane_f32(h->vf2, 0);
	K[K_E] = (float32x4_t){0.5f, 0.5f, y, y};
	K[K_C0] = s->vf[10], K[K_C1] = vmulq_n_f32(s->vf[11], y), K[K_C2] = s->vf[12], K[K_C3] = s->vf[13];
	K[K_X] = (float32x4_t){u2f(0x8008), u2f(0x8008), 4.0f, 4.0f};
	K[K_S0] = s->vf[9], K[K_S1] = s->vf[8];
	K[K_FE] = vcombine_f32(vdup_lane_f32(LO(vf5), 0), vdup_lane_f32(HI(vf5), 0));
	K[K_FD] = (float32x4_t){dyy, dyy, d2, d2};
	K[K_FR] = vcombine_f32(vdup_lane_f32(HI(vf4), 0), vdup_lane_f32(HI(vf4), 1));
	K[K_FS] = vcombine_f32(vdup_lane_f32(LO(vf4), 1), vdup_lane_f32(LO(vf4), 0));
	K[K_CA] = vsetq_lane_f32(0.0f, s->vf[3], 3), K[K_CB] = vsetq_lane_f32(0.0f, s->vf[6], 3);
	K[K_CM] = vdupq_n_f32(255.0f);
	K[K_AL] = vreinterpretq_f32_u32(vsetq_lane_u32(vgetq_lane_u32(vreinterpretq_u32_f32(s->vf[7]), 3), vdupq_n_u32(0), 3));
	const float* kt = (const float*)K;

	int32_t n = QW(b)[0] & 0x7FFF;
	const int32_t p = (int16_t)(b + 1 + (int16_t)(QW(1)[1] & 0xFFFF));
	/* n >= 3: the microcode's loops need it (fewer would run 65536 times).
	 * Assumes neither area wraps around the end of VU memory and that they
	 * do not overlap (always so far: P = B + 193, n <= 61) */
	if(n > NMAX) n = NMAX;
	float cbuf[4 * NMAX] __attribute__((aligned(16)));
	uint32_t gbuf[NMAX];
	uint32_t *vb = QW(b + 1), *vp = QW(p), *ve = vb + 12 * n, *gb = gbuf;
	float* cb = cbuf;
	uint32x2_t win = vdup_n_u32(0), fl = win, facc = win, f01 = win;
	float32x2_t arg = vdup_n_f32(0.0f);
	for(; vb + 24 <= ve; vb += 24, vp += 8, cb += 8, gb += 2)
	{
		vertices(vb, vp, cb, gb, kt, &win, &fl, &facc, &arg, 2);
		if(gb == gbuf) f01 = fl;
	}
	if(vb < ve) vertices(vb, vp, cb, gb, kt, &win, &fl, &facc, &arg, 1);

	/* registers as the vertex loop leaves them (the last vertex's flag, its
	 * XYZ2 w, the one before's flag; for n = 4 the pipeline's VI12 is the
	 * second vertex's) */
	const int32_t xyz1 = b + 3 + 3 * (n - 1);
	int32_t vi07 = (int16_t)(vget_lane_u32(facc, 0) | vget_lane_u32(facc, 1));
	h->vi[1] = (int16_t)vget_lane_u32(fl, 1);
	h->vi[12] = (int16_t)(n == 4 ? vget_lane_u32(f01, 1) : vget_lane_u32(fl, 0));
	h->vi[11] = (int16_t)(QW(xyz1)[3] & 0xFFFF);
	h->vi[6] = (int16_t)0x8008;
	h->vi[8] = h->vi[9] = (int16_t)(b + 1 + 3 * n);
	h->vi[10] = (int16_t)(p + n);
	h->vf1 = vsetq_lane_f32(vget_lane_f32(arg, 1), h->vf1, 0);

	/* GIF tag yzw = VF02.yzw: PRIM (MAXI with vf00.y), REGS (MAXI with
	 * VF01.z), the flags */
	const uint32_t regs = vgetq_lane_u32(vreinterpretq_u32_f32(vu_max(h->vf1, vdupq_n_f32(u2f(0x512)))), 2);
	QW(b)[1] = 0x30024000, QW(b)[2] = regs, QW(b)[3] = (uint32_t)vi07;
	h->vf2 = vreinterpretq_f32_u32(vsetq_lane_u32(vgetq_lane_u32(vreinterpretq_u32_f32(h->vf2), 0), vld1q_u32(QW(b)), 0));
	h->i = u2f(0x512);
	s->kicks[s->nkick++ & 63] = (uint32_t)b & 0xFFFF;
	h->vi[7] = vi07;
	if(vi07 == 0) return; /* nothing flagged */

	/* triangle pass (0x15d8..0x1780): flagged triangles, trivial reject
	 * against the guard band (subroutine 0x1810) or clipper */
	h->vi[1] = 0x3ff, h->vi[7] = (int16_t)0x8038;
	uint32_t* xw = QW(b + 3 + 3 * 2) + 3;
	const uint32_t* gk = gbuf + 2;
	int32_t last = -1, rej = 0;
	uint32_t wk = 0;
	for(int32_t k = 2; k < n; k++, xw += 12, gk++)
	{
		wk = *xw & 0x8038;
		if(wk != 0x8008) continue;
		last = k;
		if((gk[-2] & gk[-1] & gk[0]) >> 26)
		{
			*xw = 0x8010;
			rej = 1;
			continue;
		}
		rej = 0;
		h->vi[12] = clipper(s, mem, h, b, p, n, k, cbuf);
		*xw = (uint32_t)h->vi[12] & 0xFFFF;
	}
	h->vi[5] = (int16_t)(last == n - 1 ? 0x3fd : wk);
	if(last < 0) return;
	if(rej)
	{
		/* only the last rejected triangle's stores remain (a clipped one
		 * rewrites the same words at the same address) */
		scratch(mem, b, last, cbuf);
		h->vi[12] = (int16_t)0x8010;
		h->i = 4.0f;
	}
	h->vi[11] = 0x1710 / 8;
	/* VI registers saved by the last flagged triangle (ISW) */
	uint32_t* st = QW(0x3fd);
	st[0] = (uint32_t)h->vi[4] & 0xFFFF, st[1] = (uint32_t)h->vi[2] & 0xFFFF, st[2] = (uint32_t)h->vi[3] & 0xFFFF, st[3] = 0x8038;
	st[4] = (uint32_t)(p + last) & 0xFFFF, st[5] = (uint32_t)(b + 1 + 3 * last) & 0xFFFF, st[6] = (uint32_t)(b + 1 + 3 * n) & 0xFFFF;
	st[7] = 0x8008;
}

void vu_prog(vu_state* s, uint32_t* mem, uint32_t entry)
{
	hstate h;
	for(int r = 1; r <= 12; r++) h.vi[r] = s->vi[r];
	h.vf1 = s->vf[1], h.vf2 = s->vf[2], h.i = s->i;
	float32x4_t vf14 = s->vf[14];
#define VI01 h.vi[1]
#define VI02 h.vi[2]
#define VI03 h.vi[3]
#define VI04 h.vi[4]
	switch(entry)
	{
	case 0x0ed8:
		VI02 = (int16_t)(QW(1)[0] & 0xFFFF);
		VI03 = 1;
		goto init;
	case 0x0f58: goto next;
	case 0x0f88: goto run;
	default: return;
	}
again:
	VI03 = 0;
init:
	VI01 = (int16_t)(3 - VI02);
	vf14 = LQ(0);
	VI04 = VI01 >= 0 ? VI02 : 3;
	VI01 = 1;
	if(VI03 != 1) goto out; /* ends at 0x0f48 */
next:
	VI04 = (int16_t)(VI04 - 1);
	if(VI04 == 0) goto out; /* ends at 0x0f78 */
run:
	h.vi[5] = (int16_t)(vgetq_lane_u32(vreinterpretq_u32_f32(vf14), 0) & 0xFFFF);
	vf14 = vextq_f32(vf14, vf14, 1); /* mr32: (y, z, w, x) */
	batch(s, mem, &h);
	if(VI04 > 0) goto out; /* ends at 0x0f48 */
	VI01 = 1;
	if(VI02 == 1)
	{
		VI01 = 0x13;
		s->kicks[s->nkick++ & 63] = 0x13;
		s->kicks[s->nkick++ & 63] = 0x13;
	}
	VI02 = (int16_t)(VI02 - 3);
	if(VI02 > 0) goto again;
out:
	s->vf[14] = vf14;
	s->vf[1] = h.vf1, s->vf[2] = h.vf2, s->i = h.i;
	for(int r = 1; r <= 12; r++) s->vi[r] = h.vi[r];
#undef VI01
#undef VI02
#undef VI03
#undef VI04
}
