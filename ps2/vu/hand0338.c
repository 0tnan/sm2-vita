/* SM2 VU1 microprogram of overlay group 1584403315 (the 0x6c8-byte overlay at
 * VU address 0; 22 % of the city's VU1 work), entries 0x0288, 0x0308 and
 * 0x0338, rewritten by hand for the PS Vita CPU (Cortex-A9, NEON).
 *
 * Same entries and same results as the microprogram: GIF packets built in VU
 * memory, XGKICK addresses, VI registers, VF18 (batch address ring).
 *
 * What it does (read from the microcode with vusym.py, see ../NOTES.md): lit
 * triangle strips. The EE sends up to three batches per run of entries
 * (VF18 = their addresses, rotated after each batch); 0x0288 starts a set of
 * mem[1].x batches, 0x0308/0x0338 process the next one. A batch at B is a
 * GIF tag (NLOOP = vertex count) then 3 qwords per vertex, filled in place:
 *   in:  B+1+3k  ST as integers (xy)    B+2+3k  normal, bytes 0..248 (xyz)
 *        P+2k    position (integers)    P+2k+1  colour (integers), with
 *        P = B + 1 + mem[1].y
 *   out: B+1+3k  S*q, T*q, q, clip w    B+2+3k  RGBA (alpha = vf14.w)
 *        B+3+3k  XYZ2 (12.4 fixed point; w = ADC kept from the input)
 *        P+2k    position as floats (xyz)
 *   position p = itof(pos) * vf11.w, normal n = itof(n) / 124 - 1,
 *   N = vf02..vf04 * n, lights L = max(m30..m32 * N, 0) (4 lights),
 *   height y = p.y + vf05.y, colour = clamp((vf15 + vf17 min(y, vf13.x)
 *   + vf16 (min(max(y, vf13.x), vf13.y) - vf13.x) + m34..m37 * L + m33)
 *   * colour, 0, vf02.w), clip = vf06..vf09 * p, q = 1/clip.w, XYZ = clip*q
 *   with z scaled by vf10.x.
 *
 * Arithmetic follows the VU's order of operations, so results are the same
 * bits as Play!'s (HAND_FAST_RCP=1 trades the exact 1/w for a NEON estimate
 * refined twice: a few last-bit differences).
 *
 * Registers written back: VI01..VI06, VF18, VF10.yzw (GIF tag words), VF01
 * and I. The other VF temporaries (vf11/12/14.xyz, vf19..vf30, ACC, Q, MAC)
 * are not: this program reloads them before use, and no other program reads
 * them (to be confirmed for the whole game).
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

/* Constants, in the order the vertex code reads them: each is loaded once
 * per group of vertices with a post-incremented pointer (one instruction per
 * qword on ARMv7, and nothing for gcc to hoist out of the loop and spill). */
enum
{
	K_SC,              /* vf11.w (position scale), vf12.w (ST scale), vf10.x (depth scale), 1/124 */
	K_H1, K_H2,        /* height weights: (-FLT_MAX, X, X, Y), (0, X, 0, vf05.y) with X, Y = vf13.xy */
	K_P0, K_P1, K_P2, K_P3, /* projection (vf06..vf09) */
	K_MA,              /* lane masks (~0, 0), alpha (vf14.w, vf14.w) */
	K_N0, K_N1, K_N2,  /* normal transform (vf02..vf04) */
	K_L0, K_L1, K_L2,  /* 4 light directions, by component (m30..m32) */
	K_G0, K_G1, K_G2,  /* height gradient: vf15 + 0, vf17, vf16 */
	K_C0, K_C1, K_C2, K_C3, /* light colours (m34..m37) */
	K_AMB, K_CMAX,     /* m33, vf02.w */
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
/* per-vertex loops, fully unrolled (gcc -O2 would keep them as loops and put
 * the vectors on the stack) */
#define FOR(j) _Pragma("GCC unroll 2") for(int j = 0; j < NV; j++)
#define LO vget_low_f32
#define HI vget_high_f32

/* NV consecutive vertices (1 or 2) of the batch at buf (B+1+3k), positions
 * at pos (P+2k); the second vertex's inputs never overlap the first's
 * outputs (checked by the caller) */
INLINE void vertices(uint32_t* buf, uint32_t* pos, const float* k0, const int NV)
{
	const float* kp = k0;
	__asm__ volatile("" : "+r"(kp)); /* reload the constants for each group */
	int32x4_t ip[2], in[2];
	int32x2_t is[2];
	float32x4_t p[2], cl[2], N[2], L[2], c[2];
	float32x2_t q[2], t[2];
	FOR(j)
	{
		ip[j] = vld1q_s32((const int32_t*)pos + 8 * j);
		is[j] = vld1_s32((const int32_t*)buf + 12 * j);
		in[j] = vld1q_s32((const int32_t*)buf + 12 * j + 4);
	}

	/* position, written back as floats (w kept) */
	float32x4_t k = KQ(K_SC), k2;
	const float32x2_t sc = LO(k), kz = HI(k);
	FOR(j)
	{
		p[j] = vmulq_lane_f32(vcvtq_f32_s32(ip[j]), sc, 0);
		vst1_f32((float*)pos + 8 * j, LO(p[j]));
		vst1_lane_f32((float*)pos + 8 * j + 2, HI(p[j]), 0);
	}

	/* height gradient weights (min(y, X), min(max(y, X), Y) - X) */
	k = KQ(K_H1), k2 = KQ(K_H2);
	FOR(j)
	{
		float32x2_t y = vadd_f32(LO(p[j]), HI(k2));
		t[j] = vdup_lane_f32(y, 1);
		t[j] = vmax_f32(t[j], LO(k));
		t[j] = vmin_f32(t[j], HI(k));
		t[j] = vsub_f32(t[j], LO(k2));
	}

	/* clip space and 1/w */
	k = KQ(K_P0);
	FOR(j) cl[j] = vmulq_lane_f32(k, LO(p[j]), 0);
	k = KQ(K_P1);
	FOR(j) cl[j] = vmlaq_lane_f32(cl[j], k, LO(p[j]), 1);
	k = KQ(K_P2);
	FOR(j) cl[j] = vmlaq_lane_f32(cl[j], k, HI(p[j]), 0);
	k = KQ(K_P3);
	FOR(j)
	{
		cl[j] = vaddq_f32(cl[j], k);
#if HAND_FAST_RCP
		float32x2_t w = vdup_lane_f32(HI(cl[j]), 1);
		q[j] = vrecpe_f32(w);
		q[j] = vmul_f32(q[j], vrecps_f32(w, q[j]));
		q[j] = vmul_f32(q[j], vrecps_f32(w, q[j]));
#else
		q[j] = vdup_n_f32(1.0f / vget_lane_f32(HI(cl[j]), 1));
#endif
	}

	/* ST (S*q, T*q, q, clip w) and XYZ2 (12.4 fixed point, w kept) */
	k = KQ(K_MA);
	const uint32x2_t lane0 = vreinterpret_u32_f32(LO(k));
	const int32x2_t alpha = vreinterpret_s32_f32(HI(k));
	FOR(j)
	{
		float32x2_t st = vmul_lane_f32(vcvt_f32_s32(is[j]), sc, 1);
		st = vmul_f32(st, q[j]);
		vst1q_f32((float*)buf + 12 * j, vcombine_f32(st, vbsl_f32(lane0, q[j], HI(cl[j]))));
		float32x4_t xyz = vmulq_lane_f32(cl[j], q[j], 0);
		vst1_s32((int32_t*)buf + 12 * j + 8, vcvt_n_s32_f32(LO(xyz), 4));
		vst1_lane_s32((int32_t*)buf + 12 * j + 10, vcvt_n_s32_f32(vmul_f32(HI(xyz), kz), 4), 0);
	}

	/* normal -> 4 light intensities */
	k = KQ(K_N0);
	FOR(j)
	{
		float32x4_t n = vmlaq_lane_f32(vdupq_n_f32(-1.0f), vcvtq_f32_s32(in[j]), kz, 1);
		p[j] = n;
		N[j] = vmulq_lane_f32(k, LO(n), 0);
	}
	k = KQ(K_N1);
	FOR(j) N[j] = vmlaq_lane_f32(N[j], k, LO(p[j]), 1);
	k = KQ(K_N2);
	FOR(j) N[j] = vmlaq_lane_f32(N[j], k, HI(p[j]), 0);
	k = KQ(K_L0);
	FOR(j) L[j] = vmulq_lane_f32(k, LO(N[j]), 0);
	k = KQ(K_L1);
	FOR(j) L[j] = vmlaq_lane_f32(L[j], k, LO(N[j]), 1);
	k = KQ(K_L2);
	FOR(j) L[j] = vmaxq_f32(vmlaq_lane_f32(L[j], k, HI(N[j]), 0), vdupq_n_f32(0.0f));

	/* colour */
	k = KQ(K_G0), k2 = KQ(K_G1);
	FOR(j) c[j] = vmlaq_lane_f32(k, k2, t[j], 0);
	k = KQ(K_G2);
	FOR(j) c[j] = vmlaq_lane_f32(c[j], k, t[j], 1);
	k = KQ(K_C0);
	FOR(j) c[j] = vmlaq_lane_f32(c[j], k, LO(L[j]), 0);
	k = KQ(K_C1);
	FOR(j) c[j] = vmlaq_lane_f32(c[j], k, LO(L[j]), 1);
	k = KQ(K_C2);
	FOR(j) c[j] = vmlaq_lane_f32(c[j], k, HI(L[j]), 0);
	k = KQ(K_C3);
	FOR(j) c[j] = vmlaq_lane_f32(c[j], k, HI(L[j]), 1);
	k = KQ(K_AMB), k2 = KQ(K_CMAX);
	FOR(j)
	{
		c[j] = vaddq_f32(c[j], k);
		c[j] = vmulq_f32(c[j], vcvtq_f32_s32(vld1q_s32((const int32_t*)pos + 8 * j + 4)));
		c[j] = vminq_f32(vmaxq_f32(c[j], vdupq_n_f32(0.0f)), k2);
		int32x4_t rgba = vcvtq_s32_f32(c[j]);
		vst1q_s32((int32_t*)buf + 12 * j + 4, vcombine_s32(vget_low_s32(rgba), vbsl_s32(lane0, vget_high_s32(rgba), alpha)));
	}
}

#ifdef VU_HOST_MESH
/* In the port the PS Vita's GPU can do the vertices' work (GS_MESH_VS in
 * ../port/src/gs_shaders.h): the constants in its order, then the host takes
 * the inputs. 0: it cannot, batch() has to. */
int vu_mesh(vu_state* s, const uint32_t* mem, int32_t b, int32_t p, int32_t n, const float* constants);

void vu_mesh_constants(const vu_state* s, const uint32_t* mem, float32x4_t* K)
{
	/* 1/124, vf10.x * 16 (Z in 12.4) */
	float32x2_t zs = vset_lane_f32(u2f(0x3c042108), vrev64_f32(vmul_n_f32(vget_low_f32(s->vf[10]), 16.0f)), 0);
	K[0] = vcombine_f32(vtrn_f32(HI(s->vf[11]), HI(s->vf[12])).val[1], zs);
	K[1] = vcombine_f32(LO(s->vf[13]), vtrn_f32(LO(s->vf[5]), HI(s->vf[2])).val[1]);
	K[2] = s->vf[6], K[3] = s->vf[7], K[4] = s->vf[8], K[5] = s->vf[9];
	K[6] = s->vf[2], K[7] = s->vf[3], K[8] = s->vf[4];
	K[9] = LQ(30), K[10] = LQ(31), K[11] = LQ(32);
	K[12] = s->vf[15], K[13] = s->vf[17], K[14] = s->vf[16];
	K[15] = LQ(34), K[16] = LQ(35), K[17] = LQ(36), K[18] = LQ(37);
	/* ambient light, alpha: vf14.w holds the integer that goes to the GS */
	float32x2_t alpha = vcvt_f32_u32(vand_u32(vreinterpret_u32_f32(HI(s->vf[14])), vdup_n_u32(0xFF)));
	float32x4_t amb = LQ(33);
	K[19] = vcombine_f32(LO(amb), vrev64_f32(vtrn_f32(vrev64_f32(alpha), HI(amb)).val[0]));
	K[20] = K[21] = vdupq_n_f32(0.0f);
}

extern int g_hostMeshPause; /* vu1_mesh.cpp */
INLINE int mesh(vu_state* s, uint32_t* mem, int32_t b, int32_t p, int32_t n)
{
	if(g_hostMeshPause) return 0;
	float32x4_t K[22] __attribute__((aligned(16)));
	vu_mesh_constants(s, mem, K);
	return vu_mesh(s, mem, b, p, n, (const float*)K);
}
#else
#define mesh(s, mem, b, p, n) 0
#endif

static void vertices_of(vu_state* s, uint32_t* mem, int32_t b, int32_t p, int32_t n)
{
	float32x4_t K[K_N] __attribute__((aligned(16)));
	const float x13 = vgetq_lane_f32(s->vf[13], 0), y13 = vgetq_lane_f32(s->vf[13], 1);
	K[K_SC] = (float32x4_t){vgetq_lane_f32(s->vf[11], 3), vgetq_lane_f32(s->vf[12], 3), vgetq_lane_f32(s->vf[10], 0),
	                        u2f(0x3c042108) /* 1/124 as loaded by the microcode */};
	K[K_H1] = (float32x4_t){-3.4028235e38f, x13, x13, y13};
	K[K_H2] = (float32x4_t){0.0f, x13, 0.0f, vgetq_lane_f32(s->vf[5], 1)};
	K[K_P0] = s->vf[6], K[K_P1] = s->vf[7], K[K_P2] = s->vf[8], K[K_P3] = s->vf[9];
	K[K_MA] = vcombine_f32(vreinterpret_f32_u32((uint32x2_t){~0u, 0}), vdup_lane_f32(HI(s->vf[14]), 1));
	K[K_N0] = s->vf[2], K[K_N1] = s->vf[3], K[K_N2] = s->vf[4];
	K[K_L0] = LQ(30), K[K_L1] = LQ(31), K[K_L2] = LQ(32);
	K[K_G0] = vaddq_f32(s->vf[15], vdupq_n_f32(0.0f)), K[K_G1] = s->vf[17], K[K_G2] = s->vf[16];
	K[K_C0] = LQ(34), K[K_C1] = LQ(35), K[K_C2] = LQ(36), K[K_C3] = LQ(37);
	K[K_AMB] = LQ(33), K[K_CMAX] = vdupq_lane_f32(HI(s->vf[2]), 1);
	const float* kt = (const float*)K;

	/* n >= 2: the microcode's loop needs it (n < 2 would run 65536 times).
	 * Assumes neither area wraps around the end of VU memory. Two vertices at
	 * a time when the position area and the packet are apart (always so far:
	 * P = B + 154, n <= 48) */
	uint32_t *vb = QW(b + 1), *vp = QW(p), *ve = vb + 12 * n;
	if(b + 1 + 3 * n <= p || p + 2 * n <= b + 1)
		for(; vb + 24 <= ve; vb += 24, vp += 16) vertices(vb, vp, kt, 2);
	for(; vb < ve; vb += 12, vp += 8) vertices(vb, vp, kt, 1);
}

/* one batch (0x0338..0x0648 without the kick). 1: its packet has to be sent */
static int batch(vu_state* s, uint32_t* mem, int32_t b, int32_t* vi04, int32_t* vi05, int32_t* vi06)
{
	const int32_t n = (int16_t)(QW(b)[0] & 0xFFFF) & 0x7FFF;
	const int32_t p = (int16_t)(b + 1 + (int16_t)(QW(1)[1] & 0xFFFF));
	/* VF01.xy ends as the last vertex's input ST, as floats */
	float32x2_t st = vcvt_f32_s32(vld1_s32((const int32_t*)QW(b + 1 + 3 * (n - 1))));
	const int sent = mesh(s, mem, b, p, n);
	if(!sent) vertices_of(s, mem, b, p, n);

	*vi04 = *vi05 = (int16_t)(b + 1 + 3 * n);
	*vi06 = (int16_t)(p + 2 * n);
	/* GIF tag yzw = VF10.yzw: PRIM (strip, PRE) and REGS (ST, RGBAQ, XYZ2),
	 * the latter through MAXI with VF01.zw */
	float32x2_t regs = vget_high_f32(vu_max(s->vf[1], vdupq_n_f32(u2f(0x512))));
	float32x4_t vf10 = vcombine_f32(vset_lane_f32(u2f(0x30024000), vget_low_f32(s->vf[10]), 1), regs);
	vst1q_f32((float*)QW(b), vsetq_lane_f32(u2f(QW(b)[0]), vf10, 0));
	s->vf[10] = vf10;
	s->vf[1] = vcombine_f32(st, vget_high_f32(s->vf[1]));
	s->i = u2f(0x512);
	return !sent;
}

void vu_prog(vu_state* s, uint32_t* mem, uint32_t entry)
{
	int32_t vi01 = s->vi[1], vi02 = s->vi[2], vi03 = s->vi[3], vi04 = s->vi[4], vi05 = s->vi[5], vi06 = s->vi[6];
	float32x4_t vf18 = s->vf[18];
	switch(entry)
	{
	case 0x0288:
		vi01 = (int16_t)(QW(1)[0] & 0xFFFF);
		vi02 = 1;
		goto init;
	case 0x0308: goto next;
	case 0x0338: goto run;
	default: return;
	}
again:
	vi02 = 0;
init:
	vi04 = (int16_t)(3 - vi01);
	vf18 = LQ(0);
	vi03 = vi04 >= 0 ? vi01 : 3;
	vi04 = 1;
	if(vi02 != 1) goto out; /* ends at 0x02f8 */
next:
	vi03 = (int16_t)(vi03 - 1);
	if(vi03 == 0) goto out; /* ends at 0x0328 */
run:
	vi02 = (int16_t)(vgetq_lane_u32(vreinterpretq_u32_f32(vf18), 0) & 0xFFFF);
	const int send = batch(s, mem, vi02, &vi04, &vi05, &vi06);
	vf18 = vextq_f32(vf18, vf18, 1); /* mr32: (y, z, w, x) */
	if(send) s->kicks[s->nkick++ & 63] = (uint32_t)vi02 & 0xFFFF;
	if(vi03 > 0) goto out; /* ends at 0x02f8 */
	vi02 = 1;
	if(vi01 == 1)
	{
		vi02 = 0x13;
		s->kicks[s->nkick++ & 63] = 0x13;
		s->kicks[s->nkick++ & 63] = 0x13;
	}
	vi01 = (int16_t)(vi01 - 3);
	if(vi01 > 0) goto again;
out:
	s->vf[18] = vf18;
	s->vi[1] = vi01, s->vi[2] = vi02, s->vi[3] = vi03, s->vi[4] = vi04, s->vi[5] = vi05, s->vi[6] = vi06;
}
