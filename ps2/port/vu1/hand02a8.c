/* SM2 VU1 microprogram of overlay group 3589057395 (chain A, overlays at
 * VU 0x0; 5.4 % of the city's VU1 work), entry 0x02a8 (and its other
 * entries 0x0110, 0x0300, 0x1158, 0x11b0, 0x1238), rewritten by hand for the
 * PS Vita CPU (Cortex-A9, NEON).
 *
 * Same entries and same results as the microprogram: GIF packets built in VU
 * memory, XGKICK addresses, VI registers and the VF registers a later run
 * reads (see below).
 *
 * What it does (read from the microcode, see notes-3589057395.md): skinned,
 * lit meshes (characters). A series of mem[1].x batches (up to 3 per series,
 * addresses in the ring VF12) each goes through
 *   phase 1 (0x0300..0x0a30), skinning. Per vertex: normal n = -1 +
 *     itof(RGBA.xyz) / 124, position p = itof(XYZ.xyz) * vf03.w. The type
 *     word (RGBA.w, a code address / 8) picks the block: S one vertex, one
 *     matrix; Q four vertices, the first one's matrix; W one vertex, two
 *     matrices, weights xy / 248; D two vertices, the first one's two
 *     matrices, own weights; X and Y one vertex, weights xyz / 248, a
 *     second matrix used for the y, z (and Y: 1 - x - y - z, kept in
 *     vf02.w) terms. Matrices are 4 qwords at the addresses C[v].x (first)
 *     and C[v].y (second), C = B + 1 + mem[1].y, two qwords per vertex
 *     (second qword: integer weights). Normals use the first matrix only.
 *   phase 2 (0x0a38..0x0fa0), lighting and projection, per vertex:
 *     RGB = min(sum_i C_i max(L_i . n, 0) + A + spec, 255), 4 directional
 *     lights (L = mem[53..55] lanes, C_i = max(mem[57 + i], 0) * 128, A =
 *     mem[56] * 128); spec: h = vf03 + normalize(p - vf04), x = max(-(h /
 *     |h|) . n, 0), then x^16 through the float bits (itof, * 16, - 15 *
 *     0x3f800000, ftoi), spec = vf11.x x^16, alpha = min(vf11.w x^16, 255);
 *     clip = vf07..vf10 p; XYZ2 = ftoi4((vf06 clip.w + vf05 clip) / clip.w);
 *     ADC as in 0x0de8 (input w, or -1 when this vertex or one of the two
 *     before it is outside the clip volume); ST = (S, T) * vf04.w / w, Q =
 *     1 / w. GIF tag yzw = (PRIM, MAX(vf01.zw, 0x512)).
 * A series starts with a GS state packet at 0x39b (header 1, 0x0128: PRMODE
 * 0x18, textured, texture registers from mem[46..47]); after its last
 * batch, header 2 (0x0fb8) sends PRMODE 0x58 (textured, alpha blended,
 * texture from mem[48..49]) and the same packets are kicked again
 * (0x1120..0x11d0): a second texture layer weighted by the specular alpha.
 * Series of min(mem[1].x, 3) batches repeat while mem[1].x - 3k > 0.
 *
 * Phase 1 writes its results to local buffers instead of the packet (phase
 * 2 overwrites those packet words anyway), and phase 2 works on 4 vertices
 * at a time (one per NEON lane). Arithmetic follows the VU's order of
 * operations, so results are the same bits as the automatic translation
 * (HAND_FAST_RCP=1 trades the exact 1/w and 1/sqrt for NEON estimates
 * refined twice: a few last-bit differences).
 *
 * Registers written back: VI01..VI10, VF02.w, VF03, VF04, VF11, VF12 (batch
 * ring), VF13..VF15, I. Not kept: the VU temporaries (vf01.xy, vf16..vf29,
 * ACC, Q, P, MAC, CLIP), which every path writes before reading them.
 *
 * Assumes (true in every capture): NLOOP >= 3 (below, the microcode's
 * lighting loop runs 65536 times), every block of the type stream ends at
 * or before vertex NLOOP, NLOOP <= 204 (packet and command list fit in VU
 * memory: 1 + 3 NLOOP + 2 NLOOP <= 1024), and packets, command lists and
 * matrices apart and not wrapping around the end of VU memory.
 */
#include "vu_rt.h"

#ifndef HAND_FAST_RCP
#define HAND_FAST_RCP 0
#endif

#define QW(a) (mem + (((a) & 0x3FF) << 2))
#define LQ(a) vld1q_f32((const float*)QW(a))
#define INLINE static inline __attribute__((always_inline))
#define LO vget_low_f32
#define HI vget_high_f32
#define S16(x) ((int16_t)(x))
#define KICK(a) VU_KICK(s, (uint32_t)(a) & 0xFFFF)

INLINE float u2f(uint32_t u)
{
	union { uint32_t u; float f; } c = {u};
	return c.f;
}

/* constants read in order through a post-incremented pointer (one
 * instruction per qword on ARMv7; nothing for gcc to hoist and spill) */
#if defined(__arm__)
#define KQ() \
	({ \
		float32x4_t v_; \
		__asm__ volatile("vld1.32 {%e0-%f0}, [%1:128]!" : "=w"(v_), "+r"(kp) : "m"(*(const float(*)[4])kp)); \
		v_; \
	})
#else
#define KQ() (kp += 4, vld1q_f32(kp - 4))
#endif

/* 1/x and 1/sqrt(|x|) per lane, as the VU's DIV and RSQRT (rsqrt4 only
 * gets sums of squares, x >= +0: the fast path skips the |x|) */
INLINE float32x4_t rcp4(float32x4_t x)
{
#if HAND_FAST_RCP
	float32x4_t r = vrecpeq_f32(x);
	r = vmulq_f32(r, vrecpsq_f32(x, r));
	return vmulq_f32(r, vrecpsq_f32(x, r));
#else
	return (float32x4_t){1.0f / vgetq_lane_f32(x, 0), 1.0f / vgetq_lane_f32(x, 1), 1.0f / vgetq_lane_f32(x, 2),
	                     1.0f / vgetq_lane_f32(x, 3)};
#endif
}
INLINE float32x4_t rsqrt4(float32x4_t x)
{
#if HAND_FAST_RCP
	float32x4_t r = vrsqrteq_f32(x);
	r = vmulq_f32(r, vrsqrtsq_f32(vmulq_f32(x, r), r));
	return vmulq_f32(r, vrsqrtsq_f32(vmulq_f32(x, r), r));
#else
	return (float32x4_t){1.0f / __builtin_sqrtf(__builtin_fabsf(vgetq_lane_f32(x, 0))),
	                     1.0f / __builtin_sqrtf(__builtin_fabsf(vgetq_lane_f32(x, 1))),
	                     1.0f / __builtin_sqrtf(__builtin_fabsf(vgetq_lane_f32(x, 2))),
	                     1.0f / __builtin_sqrtf(__builtin_fabsf(vgetq_lane_f32(x, 3)))};
#endif
}

/* Lane loads and stores over the 4 vertices of a packet group (one every
 * 3 qwords, 48 bytes). gcc 15 builds float32x4xN_t structs through the
 * stack, so on ARMv7 these are written in asm with the registers pinned:
 * a register list over q8..q11 is d16, d18, d20, d22 (lanes 0-1) then
 * d17, d19, d21, d23 (lanes 2-3), and the address is post-incremented. */
#if defined(__arm__)
INLINE void st4l(float* p, float32x4_t a, float32x4_t b, float32x4_t c, float32x4_t d)
{
	register float32x4_t q8 __asm__("q8") = a;
	register float32x4_t q9 __asm__("q9") = b;
	register float32x4_t q10 __asm__("q10") = c;
	register float32x4_t q11 __asm__("q11") = d;
	float* w = p;
	__asm__("vst4.32 {d16[0], d18[0], d20[0], d22[0]}, [%1], %6\n\t"
	        "vst4.32 {d16[1], d18[1], d20[1], d22[1]}, [%1], %6\n\t"
	        "vst4.32 {d17[0], d19[0], d21[0], d23[0]}, [%1], %6\n\t"
	        "vst4.32 {d17[1], d19[1], d21[1], d23[1]}, [%1], %6"
	        : "=m"(*(float(*)[40])p), "+r"(w)
	        : "w"(q8), "w"(q9), "w"(q10), "w"(q11), "r"(48));
}
INLINE void st3l(float* p, float32x4_t a, float32x4_t b, float32x4_t c)
{
	register float32x4_t q8 __asm__("q8") = a;
	register float32x4_t q9 __asm__("q9") = b;
	register float32x4_t q10 __asm__("q10") = c;
	float* w = p;
	__asm__("vst3.32 {d16[0], d18[0], d20[0]}, [%1], %5\n\t"
	        "vst3.32 {d16[1], d18[1], d20[1]}, [%1], %5\n\t"
	        "vst3.32 {d17[0], d19[0], d21[0]}, [%1], %5\n\t"
	        "vst3.32 {d17[1], d19[1], d21[1]}, [%1], %5"
	        : "=m"(*(float(*)[39])p), "+r"(w)
	        : "w"(q8), "w"(q9), "w"(q10), "r"(48));
}
/* words p[0], p[1] of each vertex -> a, b */
INLINE void ld2l(const int32_t* p, int32x4_t* a, int32x4_t* b)
{
	register int32x4_t q12 __asm__("q12");
	register int32x4_t q13 __asm__("q13");
	const int32_t* r = p;
	__asm__("vld2.32 {d24[0], d26[0]}, [%2], %4\n\t"
	        "vld2.32 {d24[1], d26[1]}, [%2], %4\n\t"
	        "vld2.32 {d25[0], d27[0]}, [%2], %4\n\t"
	        "vld2.32 {d25[1], d27[1]}, [%2], %4"
	        : "=w"(q12), "=w"(q13), "+r"(r)
	        : "m"(*(const int32_t(*)[38])p), "r"(48));
	*a = q12, *b = q13;
}
/* word p[0] of each vertex */
INLINE int32x4_t ld1l(const int32_t* p)
{
	int32x4_t v;
	const int32_t* r = p;
	__asm__("vld1.32 {%e0[0]}, [%1], %3\n\t"
	        "vld1.32 {%e0[1]}, [%1], %3\n\t"
	        "vld1.32 {%f0[0]}, [%1], %3\n\t"
	        "vld1.32 {%f0[1]}, [%1], %3"
	        : "=w"(v), "+r"(r)
	        : "m"(*(const int32_t(*)[37])p), "r"(48));
	return v;
}
#else
INLINE void st4l(float* p, float32x4_t a, float32x4_t b, float32x4_t c, float32x4_t d)
{
	float32x4x4_t v = {{a, b, c, d}};
	vst4q_lane_f32(p, v, 0), vst4q_lane_f32(p + 12, v, 1), vst4q_lane_f32(p + 24, v, 2), vst4q_lane_f32(p + 36, v, 3);
}
INLINE void st3l(float* p, float32x4_t a, float32x4_t b, float32x4_t c)
{
	float32x4x3_t v = {{a, b, c}};
	vst3q_lane_f32(p, v, 0), vst3q_lane_f32(p + 12, v, 1), vst3q_lane_f32(p + 24, v, 2), vst3q_lane_f32(p + 36, v, 3);
}
INLINE void ld2l(const int32_t* p, int32x4_t* a, int32x4_t* b)
{
	*a = (int32x4_t){p[0], p[12], p[24], p[36]};
	*b = (int32x4_t){p[1], p[13], p[25], p[37]};
}
INLINE int32x4_t ld1l(const int32_t* p)
{
	return (int32x4_t){p[0], p[12], p[24], p[36]};
}
#endif

/* ---- phase 1: skinning ------------------------------------------------ */

/* type words: code address / 8 of the block that handles the vertex */
enum
{
	T_S = 0x3d0 / 8, /* one vertex, first matrix */
	T_Q = 0x450 / 8, /* four vertices, the first one's matrix */
	T_W = 0x5f0 / 8, /* one vertex, two matrices, weights xy */
	T_D = 0x6b0 / 8, /* two vertices, the first one's two matrices */
	T_X = 0x828 / 8, /* one vertex, weights xyz (y and z on the second matrix) */
	T_Y = 0x918 / 8, /* one vertex, weights xyz and 1 - x - y - z */
	T_END = 0xa38 / 8, /* written after the last vertex: phase 2 */
};
#define MAXV 208 /* NLOOP <= 204, + 4 for the last group */

typedef struct
{
	float32x4_t r0, r1, r2, r3;
} mat_t;

INLINE mat_t ldm(const uint32_t* mem, int32_t a)
{
	mat_t m = {LQ(a), LQ(a + 1), LQ(a + 2), LQ(a + 3)};
	return m;
}
/* ((r0 x + r1 y) + r2 z) + r3 1 */
INLINE float32x4_t xfp(mat_t m, float32x4_t p)
{
	float32x4_t a = vmulq_lane_f32(m.r0, LO(p), 0);
	a = vmlaq_lane_f32(a, m.r1, LO(p), 1);
	a = vmlaq_lane_f32(a, m.r2, HI(p), 0);
	return vaddq_f32(a, m.r3);
}
/* (r0 x + r1 y) + r2 z */
INLINE float32x4_t xfn(mat_t m, float32x4_t n)
{
	float32x4_t a = vmulq_lane_f32(m.r0, LO(n), 0);
	a = vmlaq_lane_f32(a, m.r1, LO(n), 1);
	return vmlaq_lane_f32(a, m.r2, HI(n), 0);
}

typedef struct
{
	float32x4_t m1, i124, i248;
	float32x2_t sc; /* lane 1: vf03.w */
} p1k_t;

/* -1 + itof(RGBA.xyz) / 124 */
INLINE float32x4_t nrm(const uint32_t* q, const p1k_t* k)
{
	return vmlaq_f32(k->m1, vcvtq_f32_s32(vld1q_s32((const int32_t*)q)), k->i124);
}
/* itof(XYZ.xyz) * vf03.w */
INLINE float32x4_t pos(const uint32_t* q, const p1k_t* k)
{
	return vmulq_lane_f32(vcvtq_f32_s32(vld1q_s32((const int32_t*)q)), k->sc, 1);
}
/* itof(C.xyz) / 248 */
INLINE float32x4_t wgt(const uint32_t* q, const p1k_t* k)
{
	return vmulq_f32(vcvtq_f32_s32(vld1q_s32((const int32_t*)q)), k->i248);
}

/* phase 1 over the batch at b: normals and positions to nw/pw. Returns the
 * number of vertices the type stream covered; *vi09: the last Y vertex's
 * second matrix address (ILW), unchanged without Y vertices. */
static int phase1(vu_state* s, uint32_t* mem, int32_t b, int32_t n, float32x4_t* nw, float32x4_t* pw, int32_t* vi09)
{
	p1k_t k;
	k.m1 = vdupq_n_f32(-1.0f);
	k.i124 = vdupq_n_f32(u2f(0x3c042108));
	k.i248 = vdupq_n_f32(u2f(0x3b842108));
	k.sc = HI(s->vf[3]);
	int32_t c = S16(S16(QW(1)[1]) + b + 1); /* command list: 2 qwords per vertex */
	int v = 0;
	const uint32_t* pk = QW(b + 1); /* ST of vertex v */
	uint32_t t = pk[7] & 0xFFFF;
	while(v < n)
	{
		const uint32_t* cv = QW(c + 2 * v);
		mat_t ma = ldm(mem, S16(cv[0]));
		const uint32_t* pv = pk + 12 * v;
		if(t == T_S)
		{
			nw[v] = xfn(ma, nrm(pv + 4, &k));
			pw[v] = xfp(ma, pos(pv + 8, &k));
			v += 1;
		}
		else if(t == T_Q)
		{
			for(int j = 0; j < 4; j++)
			{
				nw[v + j] = xfn(ma, nrm(pv + 12 * j + 4, &k));
				pw[v + j] = xfp(ma, pos(pv + 12 * j + 8, &k));
			}
			v += 4;
		}
		else if(t == T_W || t == T_D)
		{
			mat_t mb = ldm(mem, S16(cv[1]));
			int m = t == T_W ? 1 : 2;
			for(int j = 0; j < m; j++)
			{
				float32x4_t w = wgt(QW(c + 2 * v + 2 * j + 1), &k);
				float32x4_t p = pos(pv + 12 * j + 8, &k);
				nw[v + j] = xfn(ma, nrm(pv + 12 * j + 4, &k));
				pw[v + j] = vmlaq_lane_f32(vmulq_lane_f32(xfp(ma, p), LO(w), 0), xfp(mb, p), LO(w), 1);
			}
			v += m;
		}
		else if(t == T_X || t == T_Y)
		{
			mat_t mb = ldm(mem, S16(cv[1]));
			float32x4_t w = wgt(QW(c + 2 * v + 1), &k);
			float32x4_t p = pos(pv + 8, &k);
			float32x4_t pa = xfp(ma, p), pb = xfp(mb, p);
			float32x4_t a = vmlaq_lane_f32(vmulq_lane_f32(pa, LO(w), 0), pb, LO(w), 1);
			a = vmlaq_lane_f32(a, pb, HI(w), 0);
			if(t == T_Y)
			{
				*vi09 = S16(cv[1]);
				/* vf02.w = ((1 - wx) - wy) - wz */
				float32x4_t one = vdupq_n_f32(1.0f);
				float32x4_t w4 = vmlsq_lane_f32(vmlsq_lane_f32(vsubq_f32(one, vdupq_lane_f32(LO(w), 0)), one, LO(w), 1), one, HI(w), 0);
				s->vf[2] = vsetq_lane_f32(vgetq_lane_f32(w4, 0), s->vf[2], 3);
				a = vmlaq_f32(a, pb, w4);
			}
			nw[v] = xfn(ma, nrm(pv + 4, &k));
			pw[v] = a;
			v += 1;
		}
		else
			break; /* T_END (or a code the program does not have) */
		t = pk[12 * v + 7] & 0xFFFF;
	}
	return v;
}

/* ---- phase 2: lighting and projection, 4 vertices --------------------- */

enum
{
	K_CX, K_CY, K_CZ, K_CW, /* clip row c: (vf07.c, vf08.c, vf09.c, vf10.c) */
	K_S5, /* vf05.xyz, vf04.w (ST scale) */
	K_S6, /* vf06.xyz, -15 * 0x3f800000 (x^16 bias) */
	K_E,  /* vf04.xyz (eye), vf11.x (specular scale) */
	K_H,  /* vf03.xyz (half-vector light), vf11.w (alpha scale) */
	K_V2, /* vf02.xyz (ones), 16 */
	K_L0, K_L1, K_L2, /* mem[53..55]: light i in lane i */
	K_CR, K_CG, K_CB, /* light i color in lane i (max(mem[57 + i], 0) * 128) */
	K_A,  /* ambient mem[56] * 128, 255 */
	K_N
};

/* pkt: ST of the first vertex; nwp, pwp: 4 normals and 4 positions
 * (qwords). prev: clip-out mask of the previous 4 vertices; returns this
 * group's, *win_out: the ADC window. */
INLINE uint32x4_t group2(uint32_t* pkt, const float* nwp, const float* pwp, const float* k0, uint32x4_t prev,
                         uint32x4_t* win_out)
{
	const float* kp = k0;
	__asm__ volatile("" : "+r"(kp));
	const float32x4_t one = vdupq_n_f32(1.0f), zero = vdupq_n_f32(0.0f);
	float32x4x4_t P = vld4q_f32(pwp);
	const float32x4_t px = P.val[0], py = P.val[1], pz = P.val[2];

	/* clip = ((vf07 x + vf08 y) + vf09 z) + vf10 1 */
	float32x4_t k = KQ();
	float32x4_t cx = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(px, LO(k), 0), py, LO(k), 1), pz, HI(k), 0), one, HI(k), 1);
	k = KQ();
	float32x4_t cy = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(px, LO(k), 0), py, LO(k), 1), pz, HI(k), 0), one, HI(k), 1);
	k = KQ();
	float32x4_t cz = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(px, LO(k), 0), py, LO(k), 1), pz, HI(k), 0), one, HI(k), 1);
	k = KQ();
	float32x4_t cw = vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(px, LO(k), 0), py, LO(k), 1), pz, HI(k), 0), one, HI(k), 1);
	const float32x4_t q = rcp4(cw);

	/* ADC: input w (16 bits, sign-extended), or -1 if this vertex or one
	 * of the two before it is outside */
	uint32x4_t out = vorrq_u32(vorrq_u32(vcagtq_f32(cx, cw), vcagtq_f32(cy, cw)), vcagtq_f32(cz, cw));
	uint32x4_t win = vorrq_u32(vorrq_u32(out, vextq_u32(prev, out, 3)), vextq_u32(prev, out, 2));
	*win_out = win;
	int32x4_t wi = ld1l((const int32_t*)pkt + 11);
	wi = vorrq_s32(vshrq_n_s32(vshlq_n_s32(wi, 16), 16), vreinterpretq_s32_u32(win));

	/* XYZ2 = ftoi4((vf06 w + vf05 clip) q) */
	const float32x4_t k5 = KQ(), k6 = KQ();
	float32x4_t sx = vmlaq_lane_f32(vmulq_lane_f32(cw, LO(k6), 0), cx, LO(k5), 0);
	float32x4_t sy = vmlaq_lane_f32(vmulq_lane_f32(cw, LO(k6), 1), cy, LO(k5), 1);
	float32x4_t sz = vmlaq_lane_f32(vmulq_lane_f32(cw, HI(k6), 0), cz, HI(k5), 0);
	st4l((float*)pkt + 8, vreinterpretq_f32_s32(vcvtq_n_s32_f32(vmulq_f32(sx, q), 4)),
	     vreinterpretq_f32_s32(vcvtq_n_s32_f32(vmulq_f32(sy, q), 4)),
	     vreinterpretq_f32_s32(vcvtq_n_s32_f32(vmulq_f32(sz, q), 4)), vreinterpretq_f32_s32(wi));

	/* ST: (S, T) * vf04.w * q, Q = 1 * q */
	int32x4_t si, ti;
	ld2l((const int32_t*)pkt, &si, &ti);
	st3l((float*)pkt, vmulq_f32(vmulq_lane_f32(vcvtq_f32_s32(si), HI(k5), 1), q),
	     vmulq_f32(vmulq_lane_f32(vcvtq_f32_s32(ti), HI(k5), 1), q), q);

	/* specular: d = p - eye, h = vf03 + d / |d|, x = max(-(h / |h|) . n, 0) */
	const float32x4_t ke = KQ(), kh = KQ(), k2 = KQ();
	float32x4_t dx = vsubq_f32(px, vdupq_lane_f32(LO(ke), 0));
	float32x4_t dy = vsubq_f32(py, vdupq_lane_f32(LO(ke), 1));
	float32x4_t dz = vsubq_f32(pz, vdupq_lane_f32(HI(ke), 0));
	float32x4_t r = rsqrt4(vmlaq_lane_f32(vaddq_f32(vmulq_f32(dx, dx), vmulq_f32(dy, dy)), vmulq_f32(dz, dz), LO(k2), 0));
	float32x4_t hx = vmlaq_f32(vdupq_lane_f32(LO(kh), 0), dx, r);
	float32x4_t hy = vmlaq_f32(vdupq_lane_f32(LO(kh), 1), dy, r);
	float32x4_t hz = vmlaq_f32(vdupq_lane_f32(HI(kh), 0), dz, r);
	r = rsqrt4(vmlaq_lane_f32(vaddq_f32(vmulq_f32(hx, hx), vmulq_f32(hy, hy)), vmulq_f32(hz, hz), LO(k2), 0));
	float32x4x4_t N = vld4q_f32(nwp);
	const float32x4_t nx = N.val[0], ny = N.val[1], nz = N.val[2];
	float32x4_t ax = vmulq_f32(vmulq_f32(hx, r), nx);
	float32x4_t ay = vmulq_f32(vmulq_f32(hy, r), ny);
	float32x4_t az = vmulq_f32(vmulq_f32(hz, r), nz);
	float32x4_t x = vmaxq_f32(vnegq_f32(vmlaq_lane_f32(vaddq_f32(ax, ay), az, LO(k2), 0)), zero);
	/* x^16: itof(bits(x)) * 16 - 15 * 0x3f800000, max 0, ftoi, as bits */
	float32x4_t e = vmlaq_f32(vdupq_lane_f32(HI(k6), 1), vcvtq_f32_s32(vreinterpretq_s32_f32(x)), vdupq_lane_f32(HI(k2), 1));
	float32x4_t x16 = vreinterpretq_f32_s32(vcvtq_s32_f32(vmaxq_f32(e, zero)));
	float32x4_t spec = vmulq_lane_f32(x16, HI(ke), 1);
	float32x4_t alpha = vmulq_lane_f32(x16, HI(kh), 1);

	/* 4 lights: d_i = max((L0_i nx + L1_i ny) + L2_i nz, 0) */
	const float32x4_t l0 = KQ(), l1 = KQ(), l2 = KQ();
	float32x4_t d0 = vmaxq_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(nx, LO(l0), 0), ny, LO(l1), 0), nz, LO(l2), 0), zero);
	float32x4_t d1 = vmaxq_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(nx, LO(l0), 1), ny, LO(l1), 1), nz, LO(l2), 1), zero);
	float32x4_t d2 = vmaxq_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(nx, HI(l0), 0), ny, HI(l1), 0), nz, HI(l2), 0), zero);
	float32x4_t d3 = vmaxq_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(nx, HI(l0), 1), ny, HI(l1), 1), nz, HI(l2), 1), zero);

	/* RGB = min(((((C0 d0 + C1 d1) + C2 d2) + C3 d3) + A 1) + vf02 spec, 255) */
	const float32x4_t cr = KQ(), cg = KQ(), cb = KQ(), ka = KQ();
	const float32x4_t c255 = vdupq_lane_f32(HI(ka), 1);
#define COLOR(cc, al, alh, vl, vlh) \
	vcvtq_s32_f32(vminq_f32( \
	    vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(d0, LO(cc), 0), d1, LO(cc), 1), d2, HI(cc), 0), d3, HI(cc), 1), \
	                                  one, al(ka), alh), \
	                   spec, vl(k2), vlh), \
	    c255))
	int32x4_t ir = COLOR(cr, LO, 0, LO, 0);
	int32x4_t ig = COLOR(cg, LO, 1, LO, 1);
	int32x4_t ib = COLOR(cb, HI, 0, HI, 0);
#undef COLOR
	st4l((float*)pkt + 4, vreinterpretq_f32_s32(ir), vreinterpretq_f32_s32(ig), vreinterpretq_f32_s32(ib),
	     vreinterpretq_f32_s32(vcvtq_s32_f32(vminq_f32(alpha, c255))));
	return out;
}

/* the last n % 4 vertices go through a packet copy padded to 4 */
typedef struct
{
	uint32_t pkt[48] __attribute__((aligned(16)));
} tail_t;

/* phase 2 over the batch at b: returns VI01 (-1 if the last vertex's ADC
 * window is out) and VI08 (its ADC, 16 bits) */
static void phase2(vu_state* s, uint32_t* mem, int32_t b, int32_t n, const float32x4_t* nw, const float32x4_t* pw,
                   int32_t* vi01, int32_t* vi08)
{
	float32x4_t K[K_N] __attribute__((aligned(16)));
	const float32x4_t* vf = s->vf;
	const float32x4_t c128 = vdupq_n_f32(128.0f), z = vdupq_n_f32(0.0f);
	K[K_CX] = (float32x4_t){vgetq_lane_f32(vf[7], 0), vgetq_lane_f32(vf[8], 0), vgetq_lane_f32(vf[9], 0), vgetq_lane_f32(vf[10], 0)};
	K[K_CY] = (float32x4_t){vgetq_lane_f32(vf[7], 1), vgetq_lane_f32(vf[8], 1), vgetq_lane_f32(vf[9], 1), vgetq_lane_f32(vf[10], 1)};
	K[K_CZ] = (float32x4_t){vgetq_lane_f32(vf[7], 2), vgetq_lane_f32(vf[8], 2), vgetq_lane_f32(vf[9], 2), vgetq_lane_f32(vf[10], 2)};
	K[K_CW] = (float32x4_t){vgetq_lane_f32(vf[7], 3), vgetq_lane_f32(vf[8], 3), vgetq_lane_f32(vf[9], 3), vgetq_lane_f32(vf[10], 3)};
	K[K_S5] = vsetq_lane_f32(vgetq_lane_f32(vf[4], 3), vf[5], 3);
	K[K_S6] = vsetq_lane_f32(u2f(0xd06e2000), vf[6], 3);
	K[K_E] = vsetq_lane_f32(vgetq_lane_f32(vf[11], 0), vf[4], 3);
	K[K_H] = vsetq_lane_f32(vgetq_lane_f32(vf[11], 3), vf[3], 3);
	K[K_V2] = vsetq_lane_f32(16.0f, vf[2], 3);
	K[K_L0] = LQ(53), K[K_L1] = LQ(54), K[K_L2] = LQ(55);
	/* light colors: MAX(m, 0) * 128 as the VU (MAX on the raw bits) */
	float32x4_t c0 = vmulq_f32(vu_max(LQ(57), z), c128), c1 = vmulq_f32(vu_max(LQ(58), z), c128);
	float32x4_t c2 = vmulq_f32(vu_max(LQ(59), z), c128), c3 = vmulq_f32(vu_max(LQ(60), z), c128);
	float32x4x2_t t01 = vtrnq_f32(c0, c1), t23 = vtrnq_f32(c2, c3);
	K[K_CR] = vcombine_f32(LO(t01.val[0]), LO(t23.val[0]));
	K[K_CG] = vcombine_f32(LO(t01.val[1]), LO(t23.val[1]));
	K[K_CB] = vcombine_f32(HI(t01.val[0]), HI(t23.val[0]));
	K[K_A] = vsetq_lane_f32(255.0f, vmulq_f32(LQ(56), c128), 3);
	const float* kt = (const float*)K;

	uint32_t* pk = QW(b + 1);
	uint32x4_t prev = vdupq_n_u32(0), win = prev; /* FCSET 0 at the start of phase 1 */
	int v = 0;
	for(; v + 4 <= n; v += 4, pk += 48) prev = group2(pk, (const float*)(nw + v), (const float*)(pw + v), kt, prev, &win);
	int r = n - v;
	if(r)
	{
		tail_t t;
		for(int j = 0; j < 12 * r; j += 4) vst1q_u32(t.pkt + j, vld1q_u32(pk + j));
		group2(t.pkt, (const float*)(nw + v), (const float*)(pw + v), kt, prev, &win);
		for(int j = 0; j < 12 * r; j += 4) vst1q_u32(pk + j, vld1q_u32(t.pkt + j));
	}
	int last = r ? r - 1 : 3;
	int32_t f = (int32_t)(last == 0 ? vgetq_lane_u32(win, 0) : last == 1 ? vgetq_lane_u32(win, 1) : last == 2 ? vgetq_lane_u32(win, 2) : vgetq_lane_u32(win, 3));
	*vi01 = f ? -1 : 0;
	*vi08 = S16(QW(b + 3 + 3 * (n - 1))[3]);
}

/* one batch (0x0300..0x0fa0): the address comes from the ring VF12 */
static void batch(vu_state* s, uint32_t* mem, int32_t* vi)
{
	/* normals and positions from phase 1 (6.5 KB of stack) */
	float32x4_t g_nw[MAXV] __attribute__((aligned(16))), g_pw[MAXV] __attribute__((aligned(16)));
	int32_t b = S16(vgetq_lane_u32(vreinterpretq_u32_f32(s->vf[12]), 0));
	int32_t n = S16(QW(b)[0]) & 0x7FFF;
	int32_t end = S16(b + 1 + 3 * n);
	/* the type word after the last vertex sends phase 1 to phase 2 */
	const uint32x4_t tend = vdupq_n_u32(T_END);
	vst1q_u32(QW(end + 2), tend), vst1q_u32(QW(end + 1), tend), vst1q_u32(QW(end), tend);
	s->vf[12] = vextq_f32(s->vf[12], s->vf[12], 1); /* mr32 */
	int nn = n > MAXV - 4 ? MAXV - 4 : n;
	int32_t v9 = end;
	int done = phase1(s, mem, b, nn, g_nw, g_pw, &v9);
	/* a type stream shorter than NLOOP: phase 2 reads the packet as it is */
	for(int v = done; v < nn; v++) g_nw[v] = LQ(b + 2 + 3 * v), g_pw[v] = LQ(b + 3 + 3 * v);
	int32_t v1, v8;
	phase2(s, mem, b, nn, g_nw, g_pw, &v1, &v8);
	/* GIF tag yzw: PRIM, REGS = MAX(vf01.zw, 0x512) */
	float32x4_t regs = vu_max(s->vf[1], vdupq_n_f32(u2f(0x512)));
	float32x4_t vf13 = vcombine_f32(vset_lane_f32(u2f(0x30024000), LO(LQ(53)), 1), HI(regs));
	vst1q_f32((float*)QW(b), vsetq_lane_f32(u2f(QW(b)[0]), vf13, 0));
	s->vf[13] = vf13, s->vf[14] = LQ(54), s->vf[15] = LQ(55);
	s->i = u2f(0x512);
	vi[1] = v1, vi[5] = b, vi[6] = vi[7] = end, vi[8] = v8, vi[9] = v9, vi[10] = 0x147;
}

/* VU MAX/MINI of one lane against I (raw bits) */
INLINE float32x4_t maxi_lane(float32x4_t d, int lane, float32x4_t a, float i)
{
	float32x4_t m = vu_max(a, vdupq_n_f32(i));
	switch(lane)
	{
	case 0: return vsetq_lane_f32(vgetq_lane_f32(m, 0), d, 0);
	case 1: return vsetq_lane_f32(vgetq_lane_f32(m, 1), d, 1);
	case 2: return vsetq_lane_f32(vgetq_lane_f32(m, 2), d, 2);
	default: return vsetq_lane_f32(vgetq_lane_f32(m, 3), d, 3);
	}
}
#define LANE(v, l) vgetq_lane_f32(v, l)
#define SETL(v, l, x) ((v) = vsetq_lane_f32((x), (v), (l)))
INLINE void isw4(uint32_t* mem, int32_t a, int32_t x)
{
	vst1q_u32(QW(a), vdupq_n_u32((uint32_t)x & 0xFFFF));
}
INLINE void sqxy(uint32_t* mem, int32_t a, float32x4_t v)
{
	vst1_f32((float*)QW(a), LO(v));
}
INLINE void sqxyz(uint32_t* mem, int32_t a, float32x4_t v)
{
	vst1_f32((float*)QW(a), LO(v));
	vst1q_lane_f32((float*)QW(a) + 2, v, 2);
}

void vu_prog(vu_state* s, uint32_t* mem, uint32_t entry)
{
	int32_t vi[11];
	for(int r = 1; r <= 10; r++) vi[r] = s->vi[r];
#define v1 vi[1]
#define v2 vi[2]
#define v3 vi[3]
#define v4 vi[4]
#define v5 vi[5]
#define v6 vi[6]
#define v7 vi[7]
#define v8 vi[8]
	float32x4_t* vf = s->vf;
	const float32x4_t VF0 = {0.0f, 0.0f, 0.0f, 1.0f};
	switch(entry)
	{
	case 0x0110:
		v2 = S16(QW(1)[0]);
		v3 = 1;
		goto L0130;
	case 0x02a8: goto L02a8;
	case 0x0300: goto L0300;
	case 0x1158: goto L1158;
	case 0x11b0: goto L11b0;
	default: goto out; /* 0x1238: idles back to the [E] at 0x1228 */
	}
L0128: /* pass 1 header: GS state packet at 0x39b, constants */
	v3 = 0;
L0130:
	v5 = 0x13;
	v4 = 0x39b;
	s->i = u2f(0x1b);
	vf[13] = LQ(46);
	vf[12] = LQ(47);
	vf[11] = vcombine_f32(LO(LQ(51)), HI(vf[11]));
	v1 = 3;
	KICK(v5);
	vf[4] = maxi_lane(vf[4], 2, VF0, s->i), s->i = u2f(0x18);
	SETL(vf[3], 1, LANE(vf[13], 2)), SETL(vf[3], 2, LANE(vf[13], 3));
	v1 = S16(v1 - v2);
	SETL(vf[4], 1, LANE(vu_max(VF0, VF0), 1));
	KICK(v5);
	vf[4] = maxi_lane(vf[4], 0, VF0, s->i);
	SETL(vf[14], 1, LANE(vf[12], 2)), SETL(vf[14], 2, LANE(vf[12], 3));
	s->i = u2f(0x14);
	v5 = S16(v4 + 1);
	SETL(vf[3], 0, LANE(vf[3], 1)), SETL(vf[3], 1, LANE(vf[3], 2));
	sqxyz(mem, v5, vf[4]), v5 = S16(v5 + 1);
	vf[3] = maxi_lane(vf[3], 2, VF0, s->i), s->i = u2f(0x36);
	v7 = 6;
	SETL(vf[4], 0, LANE(vf[14], 1)), SETL(vf[4], 1, LANE(vf[14], 2));
	vf[4] = maxi_lane(vf[4], 2, VF0, s->i), s->i = 128.0f;
	v6 = 0x34;
	vf[14] = vcombine_f32(vset_lane_f32(LANE(vf[14], 0), LO(LQ(19)), 0), HI(LQ(19)));
	isw4(mem, v5, v7);
	sqxy(mem, v5, vf[13]), v5 = S16(v5 + 1);
	sqxyz(mem, v5, vf[3]), v5 = S16(v5 + 1);
	isw4(mem, v5, v6);
	sqxy(mem, v5, vf[12]), v5 = S16(v5 + 1);
	sqxyz(mem, v5, vf[4]), v5 = S16(v5 + 1);
	v5 = S16(v5 - v4);
	v5 = S16(v5 + 0x7fff);
	SETL(vf[14], 0, u2f((uint32_t)v5));
	vf[3] = vcombine_f32(LO(LQ(50)), vset_lane_f32(LANE(LQ(50), 2), HI(vf[3]), 0));
	vf[4] = vcombine_f32(LO(LQ(52)), vset_lane_f32(LANE(LQ(52), 2), HI(vf[4]), 0));
	SETL(vf[11], 3, LANE(vu_min(VF0, vdupq_lane_f32(LO(vf[11]), 1)), 3));
	vf[12] = LQ(0);
	vst1q_f32((float*)QW(v4), vf[14]);
	KICK(v4);
	{
		/* delay slot: vf11.xw *= I (128) */
		float32x4_t m = vmulq_f32(vf[11], vdupq_n_f32(s->i));
		vf[11] = vcombine_f32(vset_lane_f32(LANE(m, 0), LO(vf[11]), 0), vset_lane_f32(LANE(m, 3), HI(vf[11]), 1));
	}
	v4 = v1 >= 0 ? v2 : 3;
L0270:
	v1 = v3 & 3;
	if(v1 == 0) { s->pad[0] = 0x02a8; goto out; }
L02a8:
	v3 &= 0xfe;
	v1 = v3 & 4;
	v4 = S16(v4 - 1);
	if(v1 != 0 && v4 == 0) { s->pad[0] = 0x0300; goto out; }
L0300:
	batch(s, mem, vi);
	KICK(v5);
	if(v4 > 0) goto L0270;
	/* pass 2 header (0x0fb8): another GS state packet, same packets */
	v3 = 1;
	v1 = 2;
	if(v2 == 1)
	{
		v3 = 0x13;
		KICK(v3);
		KICK(v3);
	}
	v4 = 0x13;
	v5 = 0x39b;
	s->i = u2f(0x1b);
	vf[12] = LQ(48);
	vf[11] = LQ(49);
	v3 = 4;
	v6 = 3;
	KICK(v4);
	vf[4] = maxi_lane(vf[4], 2, VF0, s->i), s->i = u2f(0x58);
	SETL(vf[3], 1, LANE(vf[12], 2)), SETL(vf[3], 2, LANE(vf[12], 3));
	v6 = S16(v6 - v2);
	SETL(vf[4], 1, LANE(vu_max(VF0, VF0), 1));
	KICK(v4);
	vf[4] = maxi_lane(vf[4], 0, VF0, s->i);
	SETL(vf[13], 1, LANE(vf[11], 2)), SETL(vf[13], 2, LANE(vf[11], 3));
	s->i = u2f(0x14);
	v4 = S16(v5 + 1);
	SETL(vf[3], 0, LANE(vf[3], 1)), SETL(vf[3], 1, LANE(vf[3], 2));
	sqxyz(mem, v4, vf[4]), v4 = S16(v4 + 1);
	vf[3] = maxi_lane(vf[3], 2, VF0, s->i), s->i = u2f(0x36);
	v8 = 6;
	SETL(vf[4], 0, LANE(vf[13], 1)), SETL(vf[4], 1, LANE(vf[13], 2));
	v7 = 0x34;
	vf[13] = vcombine_f32(vset_lane_f32(LANE(vf[13], 0), LO(LQ(19)), 0), HI(LQ(19)));
	isw4(mem, v4, v8);
	vf[4] = maxi_lane(vf[4], 2, VF0, s->i);
	sqxy(mem, v4, vf[12]), v4 = S16(v4 + 1);
	sqxyz(mem, v4, vf[3]), v4 = S16(v4 + 1);
	isw4(mem, v4, v7);
	sqxy(mem, v4, vf[11]), v4 = S16(v4 + 1);
	sqxyz(mem, v4, vf[4]), v4 = S16(v4 + 1);
	v4 = S16(v4 - v5);
	v4 = S16(v4 + 0x7fff);
	SETL(vf[13], 0, u2f((uint32_t)v4));
	v3 = v1 | v3;
	vf[11] = LQ(0);
	v4 = v2;
	vst1q_f32((float*)QW(v5), vf[13]);
	KICK(v5);
	if(v6 < 0) v4 = 3;
L1120:
	v1 = v3 & 3;
	if(v1 == 0) { s->pad[0] = 0x1158; goto out; }
L1158:
	v3 &= 0xfe;
	v1 = v3 & 4;
	v4 = S16(v4 - 1);
	if(v1 != 0 && v4 == 0) { s->pad[0] = 0x11b0; goto out; }
L11b0:
	v1 = S16(vgetq_lane_u32(vreinterpretq_u32_f32(vf[11]), 0));
	vf[11] = vextq_f32(vf[11], vf[11], 1); /* mr32 */
	KICK(v1);
	if(v4 > 0) goto L1120;
	v1 = 1;
	if(v2 == 1)
	{
		v1 = 0x13;
		KICK(v1);
		KICK(v1);
	}
	v2 = S16(v2 - 3);
	if(v2 > 0) goto L0128;
	/* ends at 0x1228 */
	s->pad[0] = 0x1238;
out:
	for(int r = 1; r <= 10; r++) s->vi[r] = vi[r];
#undef v1
#undef v2
#undef v3
#undef v4
#undef v5
#undef v6
#undef v7
#undef v8
}
