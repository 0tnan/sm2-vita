/* Hand version of the VU1 program of group 2941249395 (entry 0x0000, one
 * per microprogram start): shadow volumes of boxes.
 *
 * Setup (0x0000..0x0338, automatic) then one item per box (0x0340..0x1448,
 * VI03 = mem[44].x items of 4 qwords at VI02 = 0x2d, +4 each):
 * - block 1 (0x0340): the box (centre C = it[0], half axes it[1..3]) is
 *   turned so that its corner P0 faces the light (s = clamp(dot(vf10*axis,
 *   (1,1,vf02.x)) * 1e19, -1, 1) per axis; vf01.x = product of the three
 *   signs). The six corners around P0 (its silhouette seen from the light)
 *   and C get y = max(y, -1.9) and are stored at 150..160 and 162; their
 *   projections onto the ground along vf11 ((V + vf11*-2) - vf11*V.y) at
 *   164..174 and 176 (P0). Each of the 14 points is transformed by
 *   vf05..vf08 into the next qword, and judged against its |w| (CLIP);
 *   179 = (all of 151..163 outside, any outside, same for 165..177).
 * - block 2 (0x07f0, cap at the box, unless a vertex of 151..163 is outside:
 *   then nothing if all are, else the clipper 0x1470 x6): fan from 163 over
 *   151, 153, ..., 161, 151; screen vertex = ftoi4(S * 1/S.w) with
 *   S = vf04*V.w + vf03*V; each face gets 0x0001 or 0xFFFF in xyz of the
 *   qword before its third vertex: sign of (C' - vf09).(e_k x e_k+1) * vf01.x.
 * - block 3 (0x0c28, cap on the ground, same rule with 165..177, clipper
 *   0x1c08 x3): fan from 177 over 165..175, 165, one face sign.
 * - block 4 (0x0ed8, the sides, unless any vertex is outside; clipper 0x1c08
 *   x6): strip 151, 165, 153, 167, ..., 161, 175, 151, 165, a face sign per
 *   quad from (V_k - vf09).((V_k+1 - V_k) x (164 - 150)).
 * Packets alternate between mem[178].z and .w (swapped by each block).
 *
 * 1/w as the console computes it (2026-12-27): a second ERCPR waits for the
 * first, whose result is then in P. Play! loses that result, and 155 (block
 * 2), 177 (block 3) and 151 (block 4) were scaled by an older one: until 0.54
 * the shadows had bright and dark streaks, also across the sky.
 *
 * Hybrid: blocks 1..4 and the control between them by hand; the setup, the
 * clipper paths and any item whose packets could overlap 150..179 or wrap
 * around VU memory run in the automatic translation (slow0000b.c, made by
 * vu2c_stops.py: it returns at 0x0340, 0x0c00, 0x0e90 and 0x1430).
 *
 * A9 layout: one noinline function per block, so that each one has the 16
 * NEON registers to itself; the blocks pass the vertices through VU memory
 * (150..177, reloaded) and the few scalars through H; each block reads its
 * constants in order from its own table (KQ, post-increment); outside flags
 * are computed per corner as soon as it is transformed; the face words of
 * blocks 2..4 are computed and stored first; block 4 copies the screen
 * vertices 153..161 and 165..175 from the packets of blocks 2 and 3 (both
 * ran by hand in that item), which is why the two packet buffers must not
 * overlap (bufs_ok).
 *
 * Gives the same bits as the automatic translation without fused
 * multiply-add (HAND_FAST_RCP=1 trades the exact 1/w for a NEON estimate
 * refined twice: a few last-bit differences).
 *
 * Registers written back: VI01..VI07, VF01.x, Q, P, I, CLIP. Not written:
 * VF12.xyz, VF16..VF29, ACC and MAC (temporaries; this program writes them
 * before reading them, and they are assumed dead for the other programs).
 */
#include "vu_rt.h"

#ifndef HAND_FAST_RCP
#define HAND_FAST_RCP 0
#endif

uint32_t vu_slow2941(vu_state* s, uint32_t* mem, uint32_t entry);

#ifdef HAND_STATS
#include <stdio.h>
static long g_stat[8];
#define STAT(i) (g_stat[i]++)
__attribute__((destructor)) static void stat_print(void)
{
	fprintf(stderr, "items %ld (moved to the automatic translation: %ld); blocks 2/3/4 by hand %ld/%ld/%ld; clipper 0x0aa0/0x0dc0/0x1298 %ld/%ld/%ld\n",
	        g_stat[0], g_stat[1], g_stat[2], g_stat[3], g_stat[4], g_stat[5], g_stat[6], g_stat[7]);
}
#else
#define STAT(i) ((void)0)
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

/* NEON compares: gcc without -funsafe-math-optimizations turns the
 * intrinsics into scalar VFP compares */
#if defined(__arm__)
INLINE uint32x4_t cagtq(float32x4_t a, float32x4_t b)
{
	uint32x4_t r;
	__asm__("vacgt.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b));
	return r;
}
INLINE uint32x4_t cgtq(float32x4_t a, float32x4_t b)
{
	uint32x4_t r;
	__asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b));
	return r;
}
#else
#define cagtq vcagtq_f32
#define cgtq vcgtq_f32
#endif

/* ---- constant tables, one per block, in the order the block reads them */
enum { T1_V10, T1_KS, T1_KM1, T1_KP1, T1_KC, T1_LOWY, T1_V12, T1_V11, T1_V05, T1_V06, T1_V07, T1_V08, T1_N };
/* blocks 2, 3, 4 (faces first): v09x, v09y, v09z, kf, v04, v03, tag */
enum { T2_N = 7 };
/* 16-byte aligned: read with vld1 :128 (float32x4_t alone is 8-aligned on ARMv7) */
static float32x4_t g_t1[T1_N] __attribute__((aligned(16))), g_t2[T2_N] __attribute__((aligned(16))),
    g_t3[T2_N] __attribute__((aligned(16))), g_t4[T2_N] __attribute__((aligned(16)));

/* VU MAX/MINI order: sign-magnitude integers (its own inverse) */
INLINE int32x4_t key(int32x4_t i)
{
	return veorq_s32(i, vreinterpretq_s32_u32(vshrq_n_u32(vreinterpretq_u32_s32(vshrq_n_s32(i, 31)), 1)));
}
INLINE uint32_t keyof(uint32_t u)
{
	return u & 0x80000000u ? u ^ 0x7FFFFFFFu : u;
}

static void load_tables(const vu_state* s)
{
	g_t1[T1_V10] = s->vf[10];
	/* vf02.x, 1e19, -2 (I values of block 1) */
	g_t1[T1_KS] = (float32x4_t){vgetq_lane_f32(s->vf[2], 0), u2f(0x5f0ac723), -2.0f, 0.0f};
	g_t1[T1_KM1] = vreinterpretq_f32_u32(vdupq_n_u32(keyof(0xbf800000))); /* -1 */
	g_t1[T1_KP1] = vreinterpretq_f32_u32(vdupq_n_u32(keyof(0x3f800000))); /* 1 */
	g_t1[T1_KC] = vreinterpretq_f32_u32((uint32x4_t){0x80000000u, keyof(0xbff33333), 0x80000000u, 0x80000000u});
	g_t1[T1_LOWY] = (float32x4_t){-__builtin_inff(), u2f(0xbff33333), -__builtin_inff(), -__builtin_inff()};
	g_t1[T1_V12] = vmulq_n_f32(s->vf[11], -2.0f); /* muli.xyz vf12, vf11 (I = -2) */
	g_t1[T1_V11] = s->vf[11];
	g_t1[T1_V05] = s->vf[5], g_t1[T1_V06] = s->vf[6], g_t1[T1_V07] = s->vf[7], g_t1[T1_V08] = s->vf[8];
	float32x4_t* t[3] = {g_t2, g_t3, g_t4};
	const int tag[3] = {13, 15, 14};
	for(int i = 0; i < 3; i++)
	{
		float32x4_t* k = t[i];
		*k++ = BCX(s->vf[9]), *k++ = BCY(s->vf[9]), *k++ = BCZ(s->vf[9]);
		*k++ = (float32x4_t){vgetq_lane_f32(s->vf[2], 0), 0.0f, 0.0f, 0.0f};
		*k++ = s->vf[4], *k++ = s->vf[3], *k++ = s->vf[tag[i]];
	}
}

/* loads and stores with post-increment (gcc computes each address otherwise) */
#if defined(__arm__)
#define KQ() \
	({ \
		float32x4_t v_; \
		__asm__ volatile("vld1.32 {%e0-%f0}, [%1:128]!" : "=w"(v_), "+r"(kp) : "m"(*(const float(*)[4])kp)); \
		v_; \
	})
/* load, then step n bytes (n in a register) */
#define LDN(r, n) \
	({ \
		float32x4_t v_; \
		__asm__ volatile("vld1.32 {%e0-%f0}, [%1], %2" : "=w"(v_), "+r"(r) : "r"(n), "m"(*(const float(*)[4])r)); \
		v_; \
	})
#define STN(r, v, n) __asm__ volatile("vst1.32 {%e1-%f1}, [%0], %2" : "+r"(r) : "w"(v), "r"(n) : "memory")
/* xyz of v, then step 8 + n bytes */
#define STXYZN(r, v, n) __asm__ volatile("vst1.32 {%e1}, [%0]!\n\tvst1.32 {%f1[0]}, [%0], %2" : "+r"(r) : "w"(v), "r"(n) : "memory")
/* xyz of a word in both lanes of the d register w, then step 8 + n bytes */
#define SWXYZN(r, w, n) __asm__ volatile("vst1.32 {%P1}, [%0]!\n\tvst1.32 {%P1[0]}, [%0], %2" : "+r"(r) : "w"(w), "r"(n) : "memory")
#else
#define KQ() (kp += 4, vld1q_f32(kp - 4))
#define LDN(r, n) ({ float32x4_t v_ = vld1q_f32((const float*)(r)); r = (void*)((char*)(r) + (n)); v_; })
#define STN(r, v, n) (vst1q_f32((float*)(r), v), r = (void*)((char*)(r) + (n)))
#define STXYZN(r, v, n) (vst1_f32((float*)(r), LO(v)), vst1q_lane_f32((float*)(r) + 2, v, 2), r = (void*)((char*)(r) + 8 + (n)))
#define SWXYZN(r, w, n) (vst1_u32((uint32_t*)(r), w), vst1_lane_u32((uint32_t*)(r) + 2, w, 0), r = (void*)((char*)(r) + 8 + (n)))
#endif
/* keep a step constant in a register */
#define STEP(name, n) \
	int32_t name = n; \
	__asm__("" : "+r"(name))

/* transform by vf05..vf08 (MULAX, MADDAY, MADDAZ, MADDW with vf00.w = 1) */
INLINE float32x4_t xf(float32x4_t v, float32x4_t v05, float32x4_t v06, float32x4_t v07, float32x4_t v08)
{
	return vaddq_f32(vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(v05, LO(v), 0), v06, LO(v), 1), v07, HI(v), 0), v08);
}
/* screen: S = vf04 * V.w + vf03 * V (MULAW, MADD) */
INLINE float32x4_t scr(float32x4_t v, float32x4_t v04, float32x4_t v03)
{
	return vmlaq_f32(vmulq_lane_f32(v04, HI(v), 1), v03, v);
}
#define OUT(S, r, lane) vreinterpretq_f32_s32(vcvtq_n_s32_f32(vmulq_lane_f32(S, r, lane), 4))

/* outside the clip volume: some |x|, |y|, |z| > |w| (w lane: never) */
INLINE uint32x2_t outside(float32x4_t t)
{
	const uint32x4_t m = cagtq(t, vdupq_lane_f32(HI(t), 1));
	return vpmax_u32(vget_low_u32(m), vget_high_u32(m));
}

/* 1/w of 4 vertices (DIV / ERCPR) */
INLINE float32x4_t rcp4(float32x4_t a, float32x4_t b, float32x4_t c, float32x4_t d)
{
	const float32x4_t w = vcombine_f32(vtrn_f32(HI(a), HI(b)).val[1], vtrn_f32(HI(c), HI(d)).val[1]);
#if HAND_FAST_RCP
	float32x4_t r = vrecpeq_f32(w);
	r = vmulq_f32(r, vrecpsq_f32(w, r));
	return vmulq_f32(r, vrecpsq_f32(w, r));
#else
	float32x4_t r = w;
	r = vsetq_lane_f32(1.0f / vgetq_lane_f32(w, 0), r, 0);
	r = vsetq_lane_f32(1.0f / vgetq_lane_f32(w, 1), r, 1);
	r = vsetq_lane_f32(1.0f / vgetq_lane_f32(w, 2), r, 2);
	return vsetq_lane_f32(1.0f / vgetq_lane_f32(w, 3), r, 3);
#endif
}
INLINE float32x2_t rcp1(float32x4_t a)
{
#if HAND_FAST_RCP
	const float32x2_t w = vdup_lane_f32(HI(a), 1);
	float32x2_t r = vrecpe_f32(w);
	r = vmul_f32(r, vrecps_f32(w, r));
	return vmul_f32(r, vrecps_f32(w, r));
#else
	return vdup_n_f32(1.0f / vgetq_lane_f32(a, 3));
#endif
}

/* (x, y, z) of 4 vectors, one per lane */
#define SOA3(a, b, c, d, X, Y, Z) \
	do { \
		const float32x4x2_t t0_ = vtrnq_f32(a, b), t1_ = vtrnq_f32(c, d); \
		X = vcombine_f32(LO(t0_.val[0]), LO(t1_.val[0])); \
		Y = vcombine_f32(LO(t0_.val[1]), LO(t1_.val[1])); \
		Z = vcombine_f32(HI(t0_.val[0]), HI(t1_.val[0])); \
	} while(0)

/* face words of 4 faces: N = f x g as OPMULA/OPMSUB, v = (b - vf09) * N,
 * d = (v.x + v.y) + vf02.x * v.z (ADDAY, MADDZ); 0x0001 if d * vf01.x has
 * its sign bit set (FSAND 2, ISUBIU 1), else 0xFFFF */
INLINE uint32x4_t faces4(float32x4_t f0, float32x4_t f1, float32x4_t f2, float32x4_t f3,
                         float32x4_t g0, float32x4_t g1, float32x4_t g2, float32x4_t g3,
                         float32x4_t b0, float32x4_t b1, float32x4_t b2, float32x4_t b3,
                         float32x4_t v09x, float32x4_t v09y, float32x4_t v09z, float32x4_t kf, float32x2_t v01x)
{
	float32x4_t fx, fy, fz, gx, gy, gz, bx, by, bz;
	SOA3(f0, f1, f2, f3, fx, fy, fz);
	SOA3(g0, g1, g2, g3, gx, gy, gz);
	SOA3(b0, b1, b2, b3, bx, by, bz);
	const float32x4_t nx = vmlsq_f32(vmulq_f32(fy, gz), gy, fz);
	const float32x4_t ny = vmlsq_f32(vmulq_f32(fz, gx), gz, fx);
	const float32x4_t nz = vmlsq_f32(vmulq_f32(fx, gy), gx, fy);
	const float32x4_t vx = vmulq_f32(vsubq_f32(bx, v09x), nx);
	const float32x4_t vy = vmulq_f32(vsubq_f32(by, v09y), ny);
	const float32x4_t vz = vmulq_f32(vsubq_f32(bz, v09z), nz);
	const float32x4_t d = vmlaq_lane_f32(vaddq_f32(vx, vy), vz, LO(kf), 0);
	const float32x4_t p = vmulq_lane_f32(d, v01x, 0);
	const uint32x4_t neg = vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(p), 31));
	return vbslq_u32(neg, vdupq_n_u32(1), vdupq_n_u32(0xFFFF));
}
#define WLO(w, lane) vdup_lane_u32(vget_low_u32(w), lane)
#define WHI(w, lane) vdup_lane_u32(vget_high_u32(w), lane)

/* hand state between blocks (in memory: the blocks are separate functions) */
static struct
{
	uint32_t vi[8];   /* VI01..VI07, low 16 bits */
	float32x2_t p, q; /* P register (last value read), last DIV result */
	float32x2_t v01x; /* vf01.x */
	uint32x2_t w45;   /* face words of block 4's first two quads (block 2) */
	float32x2_t r4;   /* 1/S171.w, 1/S175.w (block 3, for block 4) */
	float I;
	int clip_lazy;    /* CLIP = judgements of 171..177 (block 1 ran last) */
} H;

static uint32_t judge(float32x4_t v)
{
	const float32x4_t aw = vabsq_f32(BCW(v));
	const uint32x4_t gt = vandq_u32(cgtq(v, aw), (uint32x4_t){1, 4, 16, 0});
	const uint32x4_t lt = vandq_u32(cgtq(vnegq_f32(aw), v), (uint32x4_t){2, 8, 32, 0});
	const uint32x4_t f = vorrq_u32(gt, lt);
	uint32x2_t h = vorr_u32(vget_low_u32(f), vget_high_u32(f));
	return vget_lane_u32(vpadd_u32(h, h), 0);
}

static void to_s(vu_state* s, const uint32_t* mem)
{
	for(int r = 1; r < 8; r++)
		if(r != 2 && r != 3) s->vi[r] = (int16_t)H.vi[r];
	vst1_lane_f32((float*)&s->vf[1], H.v01x, 0);
	vst1_lane_f32(&s->q, H.q, 0);
	vst1_lane_f32(&s->p, H.p, 0);
	s->i = H.I;
	if(H.clip_lazy)
		s->clip = judge(LQ(171)) << 18 | judge(LQ(173)) << 12 | judge(LQ(175)) << 6 | judge(LQ(177));
}

static void from_s(const vu_state* s)
{
	load_tables(s);
	for(int r = 1; r < 8; r++) H.vi[r] = (uint32_t)s->vi[r] & 0xFFFF;
	H.q = vld1_dup_f32(&s->q);
	H.p = vld1_dup_f32(&s->p);
	H.v01x = vdup_lane_f32(LO(s->vf[1]), 0);
	H.I = s->i;
	H.clip_lazy = 0;
}

/* ---- block 1 (0x0340..0x07e8): box -> 150..177, 179; returns the flags
 * any1 (bit 0), all1 (16), any2 (32), all2 (48) */
static uint64_t __attribute__((noinline)) block1(uint32_t* mem, int32_t it)
{
	const float* kp = (const float*)g_t1;
	__asm__ volatile("" : "+r"(kp));
	const float32x4_t C = LQ(it), A = LQ(it + 1), B = LQ(it + 2), D = LQ(it + 3);
	float32x4_t X, Y, Z;
	{
		const float32x4_t v10 = KQ();
		const float32x4_t a = vmulq_f32(v10, A), b = vmulq_f32(v10, B), d = vmulq_f32(v10, D);
		SOA3(a, b, d, d, X, Y, Z);
	}
	const float32x4_t ks = KQ(); /* vf02.x, 1e19, -2 */
	const float32x4_t dot = vmlaq_lane_f32(vaddq_f32(X, Y), Z, LO(ks), 0);
	/* MAXI -1, MINIW 1 */
	int32x4_t kx = key(vreinterpretq_s32_f32(vmulq_lane_f32(dot, LO(ks), 1)));
	kx = vmaxq_s32(kx, vreinterpretq_s32_f32(KQ()));
	kx = vminq_s32(kx, vreinterpretq_s32_f32(KQ()));
	const float32x4_t sg = vreinterpretq_f32_s32(key(kx));
	const float32x4_t a1 = vmulq_lane_f32(A, LO(sg), 0), b1 = vmulq_lane_f32(B, LO(sg), 1), d1 = vmulq_lane_f32(D, HI(sg), 0);
	H.v01x = vdup_lane_f32(vmul_lane_f32(vmul_lane_f32(LO(sg), LO(sg), 1), HI(sg), 0), 0);
	const float32x4_t P0 = vaddq_f32(C, vaddq_f32(vaddq_f32(a1, b1), d1));
	const float32x4_t ma = vmulq_lane_f32(a1, HI(ks), 0), mb = vmulq_lane_f32(b1, HI(ks), 0), md = vmulq_lane_f32(d1, HI(ks), 0);
	/* MAXI.y vf24 (C from memory: sign-magnitude compare, other lanes kept) */
	const float32x4_t Cc = vreinterpretq_f32_s32(key(vmaxq_s32(key(vreinterpretq_s32_f32(C)), vreinterpretq_s32_f32(KQ()))));
	/* MAXI.y of computed values (default NaN, no denormal): VMAX */
	const float32x4_t lowy = KQ(), v12 = KQ(), v11 = KQ();
	const float32x4_t v05 = KQ(), v06 = KQ(), v07 = KQ(), v08 = KQ();
	uint32_t* pa = QW(150); /* 150..163 */
	uint32_t* pb = QW(164); /* 164..177 */
	STEP(n8, 8);
	STEP(n16, 16);
	uint32x2_t all1, any1, all2, any2, any6;
#define PROJ(V) vmlsq_lane_f32(vaddq_f32(V, v12), v11, LO(V), 1)
	/* one corner V: world xyz, transform, projection xyz, transform; returns
	 * (outside, outside) of the two transforms in o1, o2 */
#define CORNER(V, o1, o2) \
	do { \
		STXYZN(pa, V, n8); \
		const float32x4_t t_ = xf(V, v05, v06, v07, v08); \
		STN(pa, t_, n16); \
		const float32x4_t r_ = PROJ(V); \
		STXYZN(pb, r_, n8); \
		const float32x4_t tr_ = xf(r_, v05, v06, v07, v08); \
		STN(pb, tr_, n16); \
		o1 = outside(t_), o2 = outside(tr_); \
	} while(0)
	{
		uint32x2_t a, b, c, d;
		const float32x4_t V152 = vaddq_f32(P0, mb), V150 = vmaxq_f32(vaddq_f32(V152, ma), lowy);
		CORNER(V150, a, b);
		CORNER(vmaxq_f32(V152, lowy), c, d);
		all1 = any1 = vpmax_u32(a, c);
		all2 = any2 = any6 = vpmax_u32(b, d);
		const float32x4_t V156 = vaddq_f32(P0, md), V154 = vmaxq_f32(vaddq_f32(V156, mb), lowy);
		CORNER(V154, a, b);
		CORNER(vmaxq_f32(V156, lowy), c, d);
		const uint32x2_t h1 = vpmax_u32(a, c), h2 = vpmax_u32(b, d);
		all1 = vand_u32(all1, h1), any1 = vorr_u32(any1, h1);
		all2 = vand_u32(all2, h2), any2 = any6 = vorr_u32(any2, h2);
		const float32x4_t V160 = vaddq_f32(P0, ma), V158 = vmaxq_f32(vaddq_f32(V160, md), lowy);
		CORNER(V158, a, b);
		CORNER(vmaxq_f32(V160, lowy), c, d);
		const uint32x2_t h3 = vpmax_u32(a, c), h4 = vpmax_u32(b, d);
		all1 = vand_u32(all1, h3), any1 = vorr_u32(any1, h3);
		all2 = vand_u32(all2, h4), any2 = vorr_u32(any2, h4);
	}
	{
		/* 162 = C', 176 = projection of P0 */
		STXYZN(pa, Cc, n8);
		const float32x4_t t = xf(Cc, v05, v06, v07, v08);
		STN(pa, t, n16);
		const float32x4_t r = PROJ(vmaxq_f32(P0, lowy));
		STXYZN(pb, r, n8);
		const float32x4_t tr = xf(r, v05, v06, v07, v08);
		STN(pb, tr, n16);
		const uint32x2_t h = vpmax_u32(outside(t), outside(tr));
		const uint32x2_t h1 = vdup_lane_u32(h, 0), h2 = vdup_lane_u32(h, 1);
		all1 = vand_u32(all1, h1), any1 = vorr_u32(any1, h1);
		all2 = vand_u32(all2, h2), any2 = vorr_u32(any2, h2);
	}
#undef CORNER
#undef PROJ
	const uint32x2_t all = vpmin_u32(all1, all2), any = vpmax_u32(any1, any2);
	{
		const uint32x2x2_t zz = vzip_u32(all, any);
		vst1q_u32(QW(179), vshrq_n_u32(vcombine_u32(zz.val[0], zz.val[1]), 31));
		/* VI06 = any of 165..171 outside (FCAND 0xffffff) */
		vst1_lane_u32(&H.vi[6], vshr_n_u32(vpmax_u32(any6, any6), 31), 0);
	}
	return vget_lane_u64(vreinterpret_u64_u32(vbsl_u32(vdup_n_u32(0xFFFF0000u), all, any)), 0);
}

/* ---- block 2 (0x07f0..0x0a98): cap fan at the box, packet p (17 qwords) */
static void __attribute__((noinline)) block2(uint32_t* mem, uint32_t* p)
{
	const float* kp = (const float*)g_t2;
	__asm__ volatile("" : "+r"(kp));
	STEP(n32, 32);
	STEP(n24, 24);
	/* faces first, words stored at once (few registers live) */
	{
		const float32x4_t v09x = KQ(), v09y = KQ(), v09z = KQ(), kf = KQ();
		const uint32_t* pv = QW(150);
		const float32x4_t V150 = LDN(pv, n32), V152 = LDN(pv, n32), V154 = LDN(pv, n32), V156 = LDN(pv, n32);
		const float32x4_t V158 = LDN(pv, n32), V160 = LDN(pv, n32), Cc = LDN(pv, n32);
		const float32x4_t R164 = LDN(pv, n32);
		const float32x4_t e150 = vsubq_f32(V150, Cc), e152 = vsubq_f32(V152, Cc), e154 = vsubq_f32(V154, Cc);
		const float32x4_t e156 = vsubq_f32(V156, Cc), e158 = vsubq_f32(V158, Cc), e160 = vsubq_f32(V160, Cc);
		const float32x4_t g = vsubq_f32(R164, V150);
		const uint32x4_t wA = faces4(e160, e158, e156, e154, e158, e156, e154, e152, Cc, Cc, Cc, Cc, v09x, v09y, v09z, kf, H.v01x);
		const uint32x4_t wB = faces4(e150, e152, vsubq_f32(V152, V150), vsubq_f32(V154, V152), e160, e150, g, g, Cc, Cc, V150,
		                             V152, v09x, v09y, v09z, kf, H.v01x);
		uint32_t* po = p + 5 * 4; /* odd slots 5..15 */
		SWXYZN(po, WLO(wB, 1), n24);
		SWXYZN(po, WHI(wA, 1), n24);
		SWXYZN(po, WHI(wA, 0), n24);
		SWXYZN(po, WLO(wA, 1), n24);
		SWXYZN(po, WLO(wA, 0), n24);
		SWXYZN(po, WLO(wB, 0), n24);
		H.w45 = vget_high_u32(wB);
		/* VI05, VI06 = face words of N5 and N2 (VI01, VI04 reloaded at 0x0c00) */
		vst1q_lane_u32(&H.vi[5], wB, 0);
		vst1q_lane_u32(&H.vi[6], wA, 1);
	}
	const float32x4_t v04 = KQ(), v03 = KQ();
	const uint32_t* pt = QW(151);
	const float32x4_t S151 = scr(LDN(pt, n32), v04, v03), S153 = scr(LDN(pt, n32), v04, v03);
	const float32x4_t S155 = scr(LDN(pt, n32), v04, v03), S157 = scr(LDN(pt, n32), v04, v03);
	const float32x4_t S159 = scr(LDN(pt, n32), v04, v03), S161 = scr(LDN(pt, n32), v04, v03);
	const float32x4_t S163 = scr(LDN(pt, n32), v04, v03);
	const float32x4_t R1 = rcp4(S151, S153, S157, S159), R2 = rcp4(S161, S163, S155, S155);
	uint32_t* pe = p; /* even slots */
	STN(pe, KQ(), n32);
	STN(pe, OUT(S163, LO(R2), 1), n32);
	const float32x4_t o151 = OUT(S151, LO(R1), 0);
	STN(pe, o151, n32);
	STN(pe, OUT(S153, LO(R1), 1), n32);
	STN(pe, OUT(S155, HI(R2), 0), n32);
	STN(pe, OUT(S157, HI(R1), 0), n32);
	STN(pe, OUT(S159, HI(R1), 1), n32);
	STN(pe, OUT(S161, LO(R2), 0), n32);
	STN(pe, o151, n32);
	H.p = vdup_lane_f32(LO(R2), 1); /* 1/S163.w */
	H.q = vdup_lane_f32(LO(R2), 0); /* 1/S161.w */
}

/* ---- block 3 (0x0c28..0x0db8): cap fan on the ground, packet p (10 qwords) */
static void __attribute__((noinline)) block3(uint32_t* mem, uint32_t* p)
{
	const float* kp = (const float*)g_t3;
	__asm__ volatile("" : "+r"(kp));
	STEP(n32, 32);
	STEP(n16, 16);
	STEP(n8, 8);
	/* face of the ground cap first (few registers live) */
	uint32x2_t wD;
	{
		const float32x4_t v09x = KQ(), v09y = KQ(), v09z = KQ(), kf = KQ();
		const uint32_t* pv = QW(164);
		const float32x4_t R164 = LDN(pv, n32), R166 = LDN(pv, n16);
		pv = QW(176);
		const float32x4_t R176 = LDN(pv, n16);
		const float32x4_t f = vsubq_f32(R164, R176), g = vsubq_f32(R166, R176);
		wD = vget_low_u32(faces4(f, f, f, f, g, g, g, g, R176, R176, R176, R176, v09x, v09y, v09z, kf, H.v01x));
	}
	const float32x4_t v04 = KQ(), v03 = KQ();
	const uint32_t* pt = QW(165);
	const float32x4_t S165 = scr(LDN(pt, n32), v04, v03), S167 = scr(LDN(pt, n32), v04, v03);
	const float32x4_t S169 = scr(LDN(pt, n32), v04, v03), S171 = scr(LDN(pt, n32), v04, v03);
	const float32x4_t S173 = scr(LDN(pt, n32), v04, v03), S175 = scr(LDN(pt, n32), v04, v03);
	const float32x4_t S177 = scr(LDN(pt, n32), v04, v03);
	const float32x4_t R3 = rcp4(S165, S167, S169, S171), R4 = rcp4(S173, S175, S177, S177);
	uint32_t* pp = p;
	STN(pp, KQ(), n16);
	SWXYZN(pp, vdup_lane_u32(wD, 0), n8);
	const float32x4_t o165 = OUT(S165, LO(R3), 0);
	STN(pp, OUT(S177, HI(R4), 0), n16);
	STN(pp, o165, n16);
	STN(pp, OUT(S167, LO(R3), 1), n16);
	STN(pp, OUT(S169, HI(R3), 0), n16);
	STN(pp, OUT(S171, HI(R3), 1), n16);
	STN(pp, OUT(S173, LO(R4), 0), n16);
	STN(pp, OUT(S175, LO(R4), 1), n16);
	STN(pp, o165, n16);
	H.p = vdup_lane_f32(HI(R3), 0); /* 1/S169.w */
	H.q = vdup_lane_f32(LO(R4), 0); /* 1/S173.w */
	H.r4 = vtrn_f32(HI(R3), LO(R4)).val[1]; /* 1/S171.w, 1/S175.w */
}

/* ---- block 4 (0x0ed8..0x1290): the sides, packet p (29 qwords) = block 2's
 * packet; p3 = block 3's packet */
static void __attribute__((noinline)) block4(uint32_t* mem, uint32_t* p, const uint32_t* p3)
{
	const float* kp = (const float*)g_t4;
	__asm__ volatile("" : "+r"(kp));
	STEP(n32, 32);
	STEP(n24, 24);
	STEP(n16, 16);
	STEP(n64, 64);
	/* faces first (odd slots; the even slots read below are not touched) */
	{
		const float32x4_t v09x = KQ(), v09y = KQ(), v09z = KQ(), kf = KQ();
		const uint32_t* pv = QW(150);
		const float32x4_t V150 = LDN(pv, n32), V152 = LDN(pv, n32), V154 = LDN(pv, n32), V156 = LDN(pv, n32);
		const float32x4_t V158 = LDN(pv, n32), V160 = LDN(pv, n64);
		const float32x4_t R164 = LDN(pv, n32);
		const float32x4_t g = vsubq_f32(R164, V150);
		const uint32x4_t wC = faces4(vsubq_f32(V156, V154), vsubq_f32(V158, V156), vsubq_f32(V160, V158), vsubq_f32(V150, V160),
		                             g, g, g, g, V154, V156, V158, V160, v09x, v09y, v09z, kf, H.v01x);
		uint32_t* po = p + 5 * 4; /* odd slots 5..27 */
		const uint32x2_t w0 = vdup_lane_u32(H.w45, 0), w1 = vdup_lane_u32(H.w45, 1);
		SWXYZN(po, w0, n24); SWXYZN(po, w0, n24);
		SWXYZN(po, w1, n24); SWXYZN(po, w1, n24);
		const uint32x2_t w2 = WLO(wC, 0), w3 = WLO(wC, 1), w4 = WHI(wC, 0), w5 = WHI(wC, 1);
		SWXYZN(po, w2, n24); SWXYZN(po, w2, n24);
		SWXYZN(po, w3, n24); SWXYZN(po, w3, n24);
		SWXYZN(po, w4, n24); SWXYZN(po, w4, n24);
		SWXYZN(po, w5, n24); SWXYZN(po, w5, n24);
		/* VI04, VI05 = face words of the last quad and of the third */
		vst1q_lane_u32(&H.vi[4], wC, 3);
		vst1q_lane_u32(&H.vi[5], wC, 0);
	}
	const float32x4_t v04 = KQ(), v03 = KQ();
	/* screen vertices already in the packets: 153, 157, 159, 161 (block 2
	 * slots 6, 10, 12, 14), 165..175 (block 3 slots 3..8) */
	const uint32_t* q2 = p + 6 * 4;
	const float32x4_t o153 = LDN(q2, n64), o157 = LDN(q2, n32), o159 = LDN(q2, n32), o161 = LDN(q2, n32);
	const uint32_t* q3 = p3 + 3 * 4;
	const float32x4_t o165 = LDN(q3, n16), o167 = LDN(q3, n16), o169 = LDN(q3, n16);
	const float32x4_t o171 = LDN(q3, n16), o173 = LDN(q3, n16), o175 = LDN(q3, n16);
	const uint32_t* pt = QW(151);
	const float32x4_t S151 = scr(LDN(pt, n64), v04, v03), S155 = scr(LDN(pt, n32), v04, v03);
	const float32x4_t o151s = OUT(S151, rcp1(S151), 0);
	const float32x4_t o155 = OUT(S155, rcp1(S155), 0);
	uint32_t* pe = p; /* even slots */
	STN(pe, KQ(), n32);
	STN(pe, o151s, n32);
	STN(pe, o165, n32);
	STN(pe, o153, n32);
	STN(pe, o167, n32);
	STN(pe, o155, n32);
	STN(pe, o169, n32);
	STN(pe, o157, n32);
	STN(pe, o171, n32);
	STN(pe, o159, n32);
	STN(pe, o173, n32);
	STN(pe, o161, n32);
	STN(pe, o175, n32);
	STN(pe, o151s, n32);
	STN(pe, o165, n32);
	H.p = vdup_lane_f32(H.r4, 0); /* 1/S171.w */
	H.q = vdup_lane_f32(H.r4, 1); /* 1/S175.w */
}

INLINE void kick(vu_state* s, uint32_t* mem, uint32_t vi)
{
	VU_KICK(s, vi & 0xFFFF);
}

/* ILW.z / ILW.w of 178, then ISW.z / ISW.w swapped: returns the packet */
INLINE uint32_t swap178(uint32_t* mem)
{
	uint32_t* m = QW(178);
	const uint32_t z = m[2] & 0xFFFF, w = m[3] & 0xFFFF;
	m[2] = w, m[3] = z;
	return z;
}

/* packet buffers usable by the hand blocks: no wrap, apart from 150..179
 * and from each other */
INLINE int bufs_ok(const uint32_t* mem)
{
	const uint32_t z = mem[178 * 4 + 2] & 0x3FF, w = mem[178 * 4 + 3] & 0x3FF;
	return z + 29 <= 1024 && w + 29 <= 1024 && (z + 29 <= 150 || z >= 180) && (w + 29 <= 150 || w >= 180) &&
	       (z + 29 <= w || w + 29 <= z);
}

/* run the automatic translation from pc; returns the stop it reached */
static uint32_t slow(vu_state* s, uint32_t* mem, uint32_t pc, int32_t* vi2, int32_t* vi3)
{
	to_s(s, mem);
	s->vi[2] = *vi2, s->vi[3] = *vi3;
	pc = vu_slow2941(s, mem, pc);
	from_s(s);
	*vi2 = s->vi[2], *vi3 = s->vi[3];
	return pc;
}

static uint32_t hand_loop(vu_state* s, uint32_t* mem)
{
	from_s(s);
	int32_t vi2 = s->vi[2], vi3 = s->vi[3];
	for(;;)
	{
#ifdef HAND_TEST_DEOPT
		static unsigned t_;
		if(t_++ % 3 == 1 || !bufs_ok(mem))
#else
		if(!bufs_ok(mem))
#endif
		{
			/* the whole item in the automatic translation */
			STAT(1);
			const uint32_t pc = slow(s, mem, 0x0340, &vi2, &vi3);
			if(pc != 0x0340) return pc;
			continue;
		}
		STAT(0);
		const uint64_t fl = block1(mem, vi2);
		vi2 = (int16_t)(vi2 + 4);
		int any1 = fl & 1, all1 = (fl >> 16) & 1, any2 = (fl >> 32) & 1, all2 = (fl >> 48) & 1;
		H.vi[1] = any2, H.vi[4] = all1, H.vi[5] = any1, H.vi[7] = all2;
		H.I = u2f(0xbff33333);
		H.clip_lazy = 1;
		int slowed = 0;
		uint32_t P2 = 0, P3 = 0;
		/* 0x07e0: block 2, or 0x0aa0 */
		if(!any1)
		{
			STAT(2);
			P2 = swap178(mem);
			block2(mem, QW(P2));
			kick(s, mem, P2);
		}
		else if(!all1)
		{
			STAT(5);
			const uint32_t pc = slow(s, mem, 0x0aa0, &vi2, &vi3);
			if(pc != 0x0c00) return pc;
			slowed = 1;
		}
		/* 0x0c00 */
		if(slowed)
		{
			const uint32_t* f = QW(179);
			any1 = f[1] != 0, all1 = f[0] != 0, any2 = f[3] != 0, all2 = f[2] != 0;
		}
		H.vi[4] = any2, H.vi[1] = all2;
		if(!any2)
		{
			STAT(3);
			P3 = swap178(mem);
			block3(mem, QW(P3));
			kick(s, mem, P3);
		}
		else if(!all2)
		{
			STAT(6);
			const uint32_t pc = slow(s, mem, 0x0dc0, &vi2, &vi3);
			if(pc != 0x0e90) return pc;
			const uint32_t* f = QW(179);
			any1 = f[1] != 0, all1 = f[0] != 0, any2 = f[3] != 0, all2 = f[2] != 0;
		}
		/* 0x0e90 */
		H.vi[5] = any1 | any2, H.vi[6] = any2, H.vi[1] = all1 & all2, H.vi[4] = all2;
		if(!(any1 | any2))
		{
			/* blocks 2 and 3 ran: the packet is block 2's again */
			STAT(4);
			const uint32_t P = swap178(mem);
			block4(mem, QW(P), QW(P3));
			kick(s, mem, P);
			H.vi[1] = P;
		}
		else if(!(all1 & all2))
		{
			STAT(7);
			const uint32_t pc = slow(s, mem, 0x1298, &vi2, &vi3);
			if(pc != 0x1430) return pc;
		}
		/* 0x1430 */
		vi3 = (int16_t)(vi3 - 1);
		if(vi3 <= 0) break;
	}
	/* [E] 0x1450 */
	to_s(s, mem);
	s->pad[0] = 0x1460;
	s->vi[2] = vi2, s->vi[3] = vi3;
	return 0xFFFF;
}

void vu_prog(vu_state* s, uint32_t* mem, uint32_t entry)
{
	uint32_t pc = entry;
	for(;;)
	{
		if(pc == 0xFFFF) return;
		pc = pc == 0x0340 ? hand_loop(s, mem) : vu_slow2941(s, mem, pc);
	}
}
