/* SM2 VU1 microprogram of overlay group 4119119731 (overlays at VU 0x0,
 * 0x800, 0x1000; 7.2 % of the city's VU1 work), entries 0x0cd0, 0x0de8 and
 * 0x1260, rewritten by hand for the PS Vita CPU (Cortex-A9, NEON).
 *
 * Same entries and same results as the microprogram: GIF packets built in VU
 * memory, XGKICK addresses, VI registers, VF15, VF10.yzw and I.
 *
 * What it does (read from the microcode with vusym.py, see notes-4119119731.md):
 * flat ground (y = 0) drawn twice. A set of mem[1].x batches (up to 3 per
 * series, addresses in the ring VF15 rotated after each batch) goes through
 *   pass A (0x0e40): textured strips. Per vertex: position (X, Z) =
 *     itof(pos.xy) * vf10.x, written back as (X, 0, Z); clip = vf02 X +
 *     vf03 0 + vf04 Z + vf05; screen = vf06 clip.w + vf07 clip; XYZ2 =
 *     ftoi4(screen / w), w = ADC: the input's low 16 bits, sign-extended,
 *     or -1 if this vertex or one of the two before it is outside the clip
 *     volume; ST = (S, T) * vf09.y / w, Q = vf11.z / w; RGB = vf08 (alpha
 *     kept). GS state packet at 0x39b: PRMODE = 0x18 (textured).
 *   pass B (0x1260, if vi02 != 0): the same packets again, untextured
 *     (PRMODE = 0x48, alpha blending): RGBA = (vf14.rgb, alpha) with alpha =
 *     ftoi0(clamp((sqrt(dx^2 + dz^2) - vf13.x) * vf13.y, 0, vf13.w)), d =
 *     distance to the camera vf12 in the ground plane: distance fog.
 * Each packet is a GIF tag (NLOOP vertices) then ST, RGBA, XYZ2 per vertex;
 * positions at P = B + 1 + mem[1].y, one qword per vertex.
 *
 * Arithmetic follows the VU's order of operations, so results are the same
 * bits as the automatic translation (HAND_FAST_RCP=1 trades the exact 1/w and
 * square root for NEON estimates refined twice: a few last-bit differences).
 *
 * Registers written back: VI01..VI11, VF10.yzw (GIF tag words), VF15 (batch
 * ring), I. Not kept: the VU temporaries (vf01.xy, vf06..09 w/xz lanes,
 * vf11.xy, vf14.w, vf16..vf21, ACC, Q, P, MAC, CLIP): this program writes
 * them before reading them. (VF16 gets the last A+D tag built here; the
 * microprogram then also uses it as a temporary in both passes.)
 *
 * Assumes (true in every capture): NLOOP >= 3 (below, the microcode loops
 * 65536 times), packets and position areas apart (mem[1].y >= 3 NLOOP) and
 * not wrapping around the end of VU memory.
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

enum
{
	A_SC, /* vf10.x (position scale), vf09.y (ST scale), vf11.z (Q scale), 0 */
	A_Z3, /* vf03 * 0: the y term of the clip transform */
	A_V2, A_V4, A_V5, /* clip transform */
	A_V6, A_V7, /* screen = vf06 * w + vf07 * clip */
	A_R, A_G, A_B, /* vf08.r, .g, .b bits, each in every lane */
	A_N
};
enum
{
	B_K,   /* camera x, camera z (vf12.xz), fade start vf13.x, fade scale vf13.y */
	B_W,   /* vf13.w in every lane (alpha max) */
	B_R, B_G, B_B, /* vf14.r, .g, .b bits, each in every lane */
	B_N
};

/* 1/x per lane */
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

/* sqrt(x) per lane, x >= 0 */
INLINE float32x4_t sqrt4(float32x4_t x)
{
#if HAND_FAST_RCP
	float32x4_t r = vrsqrteq_f32(x);
	r = vmulq_f32(r, vrsqrtsq_f32(vmulq_f32(x, r), r));
	r = vmulq_f32(r, vrsqrtsq_f32(vmulq_f32(x, r), r));
	return vbslq_f32(vceqq_f32(x, vdupq_n_f32(0.0f)), vdupq_n_f32(0.0f), vmulq_f32(x, r));
#else
	return (float32x4_t){__builtin_sqrtf(vgetq_lane_f32(x, 0)), __builtin_sqrtf(vgetq_lane_f32(x, 1)),
	                     __builtin_sqrtf(vgetq_lane_f32(x, 2)), __builtin_sqrtf(vgetq_lane_f32(x, 3))};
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

/* pass A, 4 vertices: packet at pkt (ST of the first), positions at pos.
 * prev: clip-out mask of the previous 4 vertices; returns this group's. */
INLINE uint32x4_t groupA(uint32_t* pkt, uint32_t* pos, const float* k0, uint32x4_t prev, uint32x4_t* win_out)
{
	const float* kp = k0;
	__asm__ volatile("" : "+r"(kp));
	float32x4x4_t P = vld4q_f32((const float*)pos);
	float32x4_t k = KQ();
	const float32x2_t sc = LO(k), sc2 = HI(k);
	float32x4_t X = vmulq_lane_f32(vcvtq_f32_s32(vreinterpretq_s32_f32(P.val[0])), sc, 0);
	float32x4_t Z = vmulq_lane_f32(vcvtq_f32_s32(vreinterpretq_s32_f32(P.val[1])), sc, 0);
	P.val[0] = X, P.val[1] = vdupq_n_f32(0.0f), P.val[2] = Z;
	vst4q_f32((float*)pos, P);

	/* clip space: ((vf02 X + vf03 0) + vf04 Z) + vf05 1, per component */
	const float32x4_t one = vdupq_n_f32(1.0f);
	float32x4_t z3 = KQ(), v2 = KQ(), v4 = KQ(), v5 = KQ();
	float32x4_t cx = vmlaq_lane_f32(vdupq_lane_f32(LO(z3), 0), X, LO(v2), 0);
	float32x4_t cy = vmlaq_lane_f32(vdupq_lane_f32(LO(z3), 1), X, LO(v2), 1);
	float32x4_t cz = vmlaq_lane_f32(vdupq_lane_f32(HI(z3), 0), X, HI(v2), 0);
	float32x4_t cw = vmlaq_lane_f32(vdupq_lane_f32(HI(z3), 1), X, HI(v2), 1);
	cx = vmlaq_lane_f32(vmlaq_lane_f32(cx, Z, LO(v4), 0), one, LO(v5), 0);
	cy = vmlaq_lane_f32(vmlaq_lane_f32(cy, Z, LO(v4), 1), one, LO(v5), 1);
	cz = vmlaq_lane_f32(vmlaq_lane_f32(cz, Z, HI(v4), 0), one, HI(v5), 0);
	cw = vmlaq_lane_f32(vmlaq_lane_f32(cw, Z, HI(v4), 1), one, HI(v5), 1);
	const float32x4_t q = rcp4(cw);

	/* clip-out mask, ADC over this vertex and the two before it */
	uint32x4_t out = vorrq_u32(vorrq_u32(vcagtq_f32(cx, cw), vcagtq_f32(cy, cw)), vcagtq_f32(cz, cw));
	uint32x4_t win = vorrq_u32(vorrq_u32(out, vextq_u32(prev, out, 3)), vextq_u32(prev, out, 2));
	*win_out = win;
	int32x4_t wi = ld1l((const int32_t*)pkt + 11);
	wi = vorrq_s32(vshrq_n_s32(vshlq_n_s32(wi, 16), 16), vreinterpretq_s32_u32(win));

	/* screen = vf06 w + vf07 clip; XYZ2 = ftoi4(screen q) */
	float32x4_t v6 = KQ(), v7 = KQ();
	float32x4_t sx = vmlaq_lane_f32(vmulq_lane_f32(cw, LO(v6), 0), cx, LO(v7), 0);
	float32x4_t sy = vmlaq_lane_f32(vmulq_lane_f32(cw, LO(v6), 1), cy, LO(v7), 1);
	float32x4_t sz = vmlaq_lane_f32(vmulq_lane_f32(cw, HI(v6), 0), cz, HI(v7), 0);
	float32x4_t ix = vreinterpretq_f32_s32(vcvtq_n_s32_f32(vmulq_f32(sx, q), 4));
	float32x4_t iy = vreinterpretq_f32_s32(vcvtq_n_s32_f32(vmulq_f32(sy, q), 4));
	float32x4_t iz = vreinterpretq_f32_s32(vcvtq_n_s32_f32(vmulq_f32(sz, q), 4));
	/* one 4-lane store per vertex: no transpose */
	st4l((float*)pkt + 8, ix, iy, iz, vreinterpretq_f32_s32(wi));

	/* ST: (S, T) * vf09.y * q, vf11.z * q, w kept */
	int32x4_t si, ti;
	ld2l((const int32_t*)pkt, &si, &ti);
	st3l((float*)pkt, vmulq_f32(vmulq_lane_f32(vcvtq_f32_s32(si), sc, 1), q),
	     vmulq_f32(vmulq_lane_f32(vcvtq_f32_s32(ti), sc, 1), q), vmulq_lane_f32(q, sc2, 0));

	/* RGB (alpha kept) */
	float32x4_t r = KQ(), g = KQ(), bl = KQ();
	st3l((float*)pkt + 4, r, g, bl);
	return out;
}

/* pass B, 4 vertices */
INLINE void groupB(uint32_t* pkt, const uint32_t* pos, const float* k0)
{
	const float* kp = k0;
	__asm__ volatile("" : "+r"(kp));
	float32x4x4_t P = vld4q_f32((const float*)pos);
	const float32x4_t one = vdupq_n_f32(1.0f);
	float32x4_t k = KQ(), w = KQ();
	float32x4_t dx = vmlsq_lane_f32(P.val[0], one, LO(k), 0);
	float32x4_t dz = vmlsq_lane_f32(P.val[2], one, LO(k), 1);
	float32x4_t d = sqrt4(vmlaq_f32(vmulq_f32(dx, dx), dz, dz));
	d = vmulq_lane_f32(vmlsq_lane_f32(d, one, HI(k), 0), HI(k), 1);
	d = vminq_f32(vmaxq_f32(d, vdupq_n_f32(0.0f)), w);
	/* RGBA: one 4-lane store per vertex */
	float32x4_t r = KQ(), g = KQ(), bl = KQ();
	st4l((float*)pkt + 4, r, g, bl, vreinterpretq_f32_s32(vcvtq_s32_f32(d)));
}

/* the last n % 4 vertices go through copies padded to 4 */
typedef struct
{
	uint32_t pkt[48] __attribute__((aligned(16)));
	uint32_t pos[16] __attribute__((aligned(16)));
} tail_t;

INLINE void tail_in(tail_t* t, const uint32_t* pkt, const uint32_t* pos, int r)
{
	/* no memcpy: the Vita build is freestanding */
	const uint32x4_t z = vdupq_n_u32(0);
	for(int j = 0; j < 4; j++)
	{
		int in = j < r;
		for(int k = 0; k < 3; k++) vst1q_u32(t->pkt + 12 * j + 4 * k, in ? vld1q_u32(pkt + 12 * j + 4 * k) : z);
		vst1q_u32(t->pos + 4 * j, in ? vld1q_u32(pos + 4 * j) : z);
	}
}
INLINE void tail_out(const tail_t* t, uint32_t* pkt, uint32_t* pos, int r)
{
	for(int j = 0; j < r; j++)
	{
		for(int k = 0; k < 3; k++) vst1q_u32(pkt + 12 * j + 4 * k, vld1q_u32(t->pkt + 12 * j + 4 * k));
		vst1q_u32(pos + 4 * j, vld1q_u32(t->pos + 4 * j));
	}
}

/* pass A over the batch at b (0x0e40..0x10a8): returns the last vertex's
 * ADC flag (0 or -1) and its ADC word */
static void passA(vu_state* s, uint32_t* mem, int32_t b, int32_t n, int32_t p, int32_t* vi01, int32_t* vi11)
{
	float32x4_t K[A_N] __attribute__((aligned(16)));
	K[A_SC] = (float32x4_t){vgetq_lane_f32(s->vf[10], 0), vgetq_lane_f32(s->vf[9], 1), vgetq_lane_f32(s->vf[11], 2), 0.0f};
	K[A_Z3] = vmulq_f32(s->vf[3], vdupq_n_f32(0.0f));
	K[A_V2] = s->vf[2], K[A_V4] = s->vf[4], K[A_V5] = s->vf[5];
	K[A_V6] = s->vf[6], K[A_V7] = s->vf[7];
	K[A_R] = vdupq_lane_f32(LO(s->vf[8]), 0), K[A_G] = vdupq_lane_f32(LO(s->vf[8]), 1), K[A_B] = vdupq_lane_f32(HI(s->vf[8]), 0);
	const float* kt = (const float*)K;

	uint32_t *pk = QW(b + 1), *ps = QW(p), *pe = ps + 4 * n;
	uint32x4_t prev = vdupq_n_u32(0), win = prev; /* FCSET 0 */
	for(; ps + 16 <= pe; pk += 48, ps += 16) prev = groupA(pk, ps, kt, prev, &win);
	int r = (int)(pe - ps) / 4;
	if(r)
	{
		tail_t t;
		tail_in(&t, pk, ps, r);
		groupA(t.pkt, t.pos, kt, prev, &win);
		tail_out(&t, pk, ps, r);
	}
	/* last vertex: VI01 = -(clip out), VI11 = its ADC (16 bits) */
	int last = r ? r - 1 : 3;
	int32_t f = (int32_t)vgetq_lane_u32(win, 0);
	if(last == 1) f = (int32_t)vgetq_lane_u32(win, 1);
	if(last == 2) f = (int32_t)vgetq_lane_u32(win, 2);
	if(last == 3) f = (int32_t)vgetq_lane_u32(win, 3);
	*vi01 = f ? -1 : 0;
	*vi11 = (int16_t)(QW(b + 3 + 3 * (n - 1))[3] & 0xFFFF);
}

static void passB(vu_state* s, uint32_t* mem, int32_t b, int32_t n, int32_t p)
{
	float32x4_t K[B_N] __attribute__((aligned(16)));
	K[B_K] = (float32x4_t){vgetq_lane_f32(s->vf[12], 0), vgetq_lane_f32(s->vf[12], 2), vgetq_lane_f32(s->vf[13], 0),
	                       vgetq_lane_f32(s->vf[13], 1)};
	K[B_W] = vdupq_lane_f32(HI(s->vf[13]), 1);
	K[B_R] = vdupq_lane_f32(LO(s->vf[14]), 0), K[B_G] = vdupq_lane_f32(LO(s->vf[14]), 1);
	K[B_B] = vdupq_lane_f32(HI(s->vf[14]), 0);
	const float* kt = (const float*)K;

	uint32_t *pk = QW(b + 1), *ps = QW(p), *pe = ps + 4 * n;
	for(; ps + 16 <= pe; pk += 48, ps += 16) groupB(pk, ps, kt);
	int r = (int)(pe - ps) / 4;
	if(r)
	{
		tail_t t;
		tail_in(&t, pk, ps, r);
		groupB(t.pkt, t.pos, kt);
		tail_out(&t, pk, ps, r);
	}
}

#ifdef VU_HOST_MESH
/* ../port/src/vu1_mesh.cpp: the batch, before pass A, for a model that is being kept */
void vu_ground(vu_state* s, const uint32_t* mem, int32_t b, int32_t p, int32_t n);
/* What makes the port's GS_MESH_VS do pass A (0) or B (1) on vertices at (x, 0, z). It does not see which vertices are out
 * of the clip volume: their triangles must not be sent. */
void vu_ground_constants(const vu_state* s, int pass, float32x4_t* K)
{
	const float32x4_t zero = vdupq_n_f32(0.0f);
	for(int i = 0; i < 22; i++) K[i] = zero;
	K[0] = (float32x4_t){vgetq_lane_f32(s->vf[10], 0), vgetq_lane_f32(s->vf[9], 1) / vgetq_lane_f32(s->vf[11], 2), 0.0f, 16.0f};
	K[1] = (float32x4_t){0.0f, 0.0f, 0.0f, 255.0f};
	/* screen = vf06 clip.w + vf07 clip, w = clip.w, in one matrix: rounded once */
	float v6[4], v7[4];
	vst1q_f32(v6, s->vf[6]), vst1q_f32(v7, s->vf[7]);
	static const int from[3] = {2, 4, 5};
	for(int i = 0; i < 3; i++)
	{
		float v[4], o[4];
		vst1q_f32(v, s->vf[from[i]]);
		for(int a = 0; a < 3; a++) o[a] = (float)((double)v6[a] * v[3] + (double)v7[a] * v[a]);
		o[3] = v[3];
		K[from[i]] = vld1q_f32(o);
	}
	const uint32x4_t color = vandq_u32(vreinterpretq_u32_f32(s->vf[pass ? 14 : 8]), vdupq_n_u32(0xFF));
	K[12] = vsetq_lane_f32(0.0f, vcvtq_f32_u32(color), 3);
	if(pass)
	{
		K[20] = (float32x4_t){vgetq_lane_f32(s->vf[12], 0), vgetq_lane_f32(s->vf[12], 2), vgetq_lane_f32(s->vf[13], 0), vgetq_lane_f32(s->vf[13], 1)};
		K[21] = vsetq_lane_f32(vgetq_lane_f32(s->vf[13], 3), zero, 0);
	}
	/* the program leaves in the memory's alpha what was there: most of the time pass B's of the batch before, at its highest */
	else K[19] = vsetq_lane_f32((float)(int)vgetq_lane_f32(s->vf[13], 3), zero, 3);
}
#endif

#define KICK(a) VU_KICK(s, (uint32_t)(a) & 0xFFFF)
#define S16(x) ((int16_t)(x))

/* GS state packet at 0x39b: GIF tag (A+D, NLOOP 1, EOP) then PRMODE = prm */
static void state_packet(uint32_t* mem, uint32_t prm, float32x4_t* tag, float32x4_t* data)
{
	*data = (float32x4_t){u2f(prm), 0.0f, u2f(0x1b), vgetq_lane_f32(*data, 3)};
	vst1_f32((float*)QW(0x39c), LO(*data));
	vst1_lane_f32((float*)QW(0x39c) + 2, HI(*data), 0);
	*tag = vsetq_lane_f32(u2f(0xFFFF8001u), LQ(19), 0);
	vst1q_f32((float*)QW(0x39b), *tag);
}

void vu_prog(vu_state* s, uint32_t* mem, uint32_t entry)
{
	int32_t v1 = s->vi[1], v2 = s->vi[2], v3 = s->vi[3], v4 = s->vi[4], v5 = s->vi[5], v6 = s->vi[6];
	int32_t v7 = s->vi[7], v8 = s->vi[8], v9 = s->vi[9], v10 = s->vi[10], v11 = s->vi[11];
	float32x4_t vf15 = s->vf[15], vf16 = s->vf[16];
	int32_t n, p;
	switch(entry)
	{
	case 0x0cd0:
		v3 = S16(QW(1)[0]);
		v4 = 1;
		goto L0cf0;
	case 0x0de8: goto L0de8;
	case 0x1260: goto L1260;
	default: return;
	}
L0ce8:
	v4 = 0;
L0cf0: /* pass A state packet (vf16 = data, vf15 = tag) */
	v5 = 0x39b;
	s->i = u2f(0x18);
	KICK(0x13);
	KICK(0x13);
	state_packet(mem, 0x18, &vf15, &vf16);
	v6 = 0x13;
	v1 = S16(0x8001);
	if(v2 == 0) v4 |= 4;
	v1 = S16(3 - v3);
	vf15 = LQ(0);
	v6 = v1 >= 0 ? v3 : 3;
L0db0:
	v1 = v4 & 3;
	if(v1 == 0) { s->pad[0] = 0x0de8; goto out; }
L0de8:
	v4 &= 0xfe;
	v1 = v4 & 4;
	v6 = S16(v6 - 1);
	if(v1 != 0 && v6 == 0) { s->pad[0] = 0x0e40; goto out; }
	/* pass A */
	v7 = S16(vgetq_lane_u32(vreinterpretq_u32_f32(vf15), 0));
	n = S16(QW(v7)[0]) & 0x7FFF;
	p = S16(S16(QW(1)[1]) + v7 + 1);
	vf15 = vextq_f32(vf15, vf15, 1); /* mr32 */
#ifdef VU_HOST_MESH
	vu_ground(s, mem, v7, p, n);
#endif
	passA(s, mem, v7, n, p, &v1, &v11);
	v11 = S16(v11 | v1);
	v8 = v9 = S16(v7 + 1 + 3 * n);
	v10 = S16(p + n);
	{
		/* GIF tag yzw = VF10.yzw: PRIM and REGS, the latter through MAXI with VF01.zw */
		float32x2_t regs = HI(vu_max(s->vf[1], vdupq_n_f32(u2f(0x512))));
		float32x4_t vf10 = vcombine_f32(vset_lane_f32(u2f(0x30024000), LO(s->vf[10]), 1), regs);
		vst1q_f32((float*)QW(v7), vsetq_lane_f32(u2f(QW(v7)[0]), vf10, 0));
		s->vf[10] = vf10;
		s->i = u2f(0x512);
	}
	if(v5 > 0)
	{
		KICK(v5);
		v5 = 0;
	}
	KICK(v7);
	if(v6 > 0) goto L0db0;
	v4 = 1;
	v1 = 2;
	if(v3 == 1)
	{
		v4 = 0x13;
		KICK(0x13);
		KICK(0x13);
	}
	if(v2 == 0) goto L1660;
	/* pass B state packet (vf15 = data, vf16 = tag) */
	v4 = 0x39b;
	s->i = u2f(0x48);
	v8 = 0x13;
	KICK(0x13);
	v5 = 6;
	v7 = S16(3 - v3);
	KICK(0x13);
	state_packet(mem, 0x48, &vf16, &vf15);
	vf15 = LQ(0);
	v6 = v7 >= 0 ? v3 : 3;
L11d0:
	v1 = v5 & 3;
	if(v1 == 0) { s->pad[0] = 0x1208; goto out; }
	v5 &= 0xfe;
	v1 = v5 & 4;
	v6 = S16(v6 - 1);
	if(v1 != 0 && v6 == 0) { s->pad[0] = 0x1260; goto out; }
L1260: /* pass B */
	v1 = S16(vgetq_lane_u32(vreinterpretq_u32_f32(vf15), 0));
	n = S16(QW(v1)[0]) & 0x7FFF;
	p = S16(S16(QW(1)[1]) + v1 + 1);
	vf15 = vextq_f32(vf15, vf15, 1); /* mr32 */
	passB(s, mem, v1, n, p);
	v10 = S16(2 * n);
	v7 = v8 = S16(v1 + 1 + 3 * n);
	v9 = S16(p + n);
	if(v4 > 0)
	{
		KICK(v4);
		v4 = 0;
	}
	KICK(v1);
	if(v6 > 0) goto L11d0;
	v1 = 1;
	if(v3 == 1)
	{
		v1 = 0x13;
		KICK(0x13);
		KICK(0x13);
	}
L1660:
	v3 = S16(v3 - 3);
	if(v3 > 0) goto L0ce8;
	s->pad[0] = 0x1690;
out:
	s->vf[15] = vf15;
	s->vf[16] = vf16;
	s->vi[1] = v1, s->vi[2] = v2, s->vi[3] = v3, s->vi[4] = v4, s->vi[5] = v5, s->vi[6] = v6;
	s->vi[7] = v7, s->vi[8] = v8, s->vi[9] = v9, s->vi[10] = v10, s->vi[11] = v11;
}
