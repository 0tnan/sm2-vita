/* SM2 VU1 microprogram of overlay group 3589195635 (the 0x2bd0-byte overlay at
 * VU address 0; 8.3 % of the city's VU1 work), entries 0x13b0, 0x03e8, 0x0418
 * and 0x2138, rewritten for the PS Vita CPU (Cortex-A9, NEON).
 *
 * Hybrid: the vertex batches (0x0418, 0x1408, 0x2138, nearly all of the work)
 * are hand-written; the code between them (run and set control, GIF packets
 * at 0x39b) and the rare cases run in the automatic translation
 * vu_slow3589() (slow13b0.c, made by vu2c_stops.py), which stops at a batch
 * head and returns its address. The same entries and the same results as the
 * microprogram: GIF packets built in VU memory, XGKICK addresses, VI
 * registers, VF11 (batch address ring), VF01, I, Q and the clip flag.
 *
 * What it does (read from the microcode with vusym.py, see notes-3589195635.md):
 * flat-coloured triangle strips, then an optional second pass that marks the
 * triangles outside the view volume. A batch at B (B = VF11.x, then VF11
 * rotated) is a GIF tag (NLOOP = vertex count N) then 3 qwords per vertex,
 * with P = B + 1 + mem[1].y:
 *   pass 1 (batches 0x0418 and 0x1408, the same code):
 *     p = itof(P+2k) * 0.02, written back as floats (w kept)
 *     clip = vf02..vf05 * p, q = 1/clip.w
 *     B+1+3k = (itof(P+2k+1).xy * 0.005 * q, q, clip.w)     (ST, Q)
 *     B+2+3k = vf10                                          (RGBA)
 *     B+3+3k = ftoi4(clip.xyz * q), w kept                   (XYZ2, ADC)
 *     B = (NLOOP, 0x30024000, max(vf01.zw, 0x512))           (GIF tag)
 *   pass 1 (batch 0x2138, a second pass on the same buffers):
 *     (B+1+3k).xy = (m52..m55 * float position).xy * (B+1+3k).z
 *   pass 2 (all three, when mem[49].x != 0): c = vf06..vf09 * position,
 *     triangle (k-2, k-1, k) outside the frustum (clip test against |w|)
 *     and fully beyond one plane of the 4x wider box: XYZ2 w of vertex k
 *     = 0x8010 (no drawing kick), registers and vertices saved at mem[20].z
 *     and 1021..1022. Vertices already marked 0x8010 are skipped. Crossing
 *     triangles go to the microcode's clipper (0x0848/0x1838/0x24b0), never
 *     seen in the captures: the hand version then runs the whole pass 2 in
 *     the automatic translation instead (vu_slow3589 at 0x0600/0x15f0/0x2268).
 *
 * Arithmetic follows the VU's order of operations, so results are the same
 * bits as the automatic translation (HAND_FAST_RCP=1 trades the exact 1/w
 * for a NEON estimate refined twice: a few last-bit differences).
 *
 * Registers written back by a hand batch: VI01, VI05/VI04 (base), VI06..VI10,
 * VF01.xy, VF11, I, Q, CLIP. Not written: the VF temporaries vf12..vf24, ACC
 * and MAC; no code of this program reads them before writing them (checked
 * with live.py from every batch end) and other programs are assumed not to
 * read them either.
 */
#include "vu_rt.h"

#ifndef HAND_FAST_RCP
#define HAND_FAST_RCP 0
#endif

uint32_t vu_slow3589(vu_state* s, uint32_t* mem, uint32_t entry);

#define QW(a) (mem + (((a) & 0x3FF) << 2))
#define LQ(a) vld1q_f32((const float*)QW(a))
#define INLINE static inline __attribute__((always_inline))
#define LO vget_low_f32
#define HI vget_high_f32
#define FOR(j) _Pragma("GCC unroll 2") for(int j = 0; j < NV; j++)

#ifdef HAND_STATS
#include <stdio.h>
#include <stdlib.h>
long g_stat[8];
#define STAT(i) (g_stat[i]++)
#else
#define STAT(i) ((void)0)
#endif

INLINE float u2f(uint32_t u)
{
	union { uint32_t u; float f; } c = {u};
	return c.f;
}

/* Constants, in the order the vertex code reads them (see hand0338.c) */
enum
{
	K_SC,                   /* 0.02, 0.005 (I values), lane mask (~0, 0) */
	K_P0, K_P1, K_P2, K_P3, /* projection vf02..vf05 */
	K_MXYZ,                 /* lane mask (~0, ~0, ~0, 0) */
	K_RGBA,                 /* vf10 */
	K_C0, K_C1, K_C2, K_C3, /* pass-2 frustum transform vf06..vf09 */
	K_N
};
enum
{
	KC_T0, KC_T1,           /* (m52.xy, m53.xy), (m54.xy, m55.xy) */
	KC_C0, KC_C1, KC_C2, KC_C3,
	KC_N
};

#if defined(__arm__)
#define KQ(i) \
	({ \
		float32x4_t v_; \
		__asm__ volatile("vld1.32 {%e0-%f0}, [%1:128]!" : "=w"(v_), "+r"(kp) : "m"(*(const float(*)[4])kp)); \
		v_; \
	})
#else
#define KQ(i) (kp += 4, vld1q_f32(kp - 4))
#endif

/* pass 2 data, per vertex: c (frustum space) and the clip test against |w|
 * (4 bytes, nonzero when outside) */
#define NMAX 344
static float32x4_t g_c[NMAX] __attribute__((aligned(16)));
static uint32_t g_out[NMAX + 2];

/* pass-2 part of the vertex code: c = vf06..vf09 * p, |c.xyz| > |c.w| */
INLINE void frustum(const float32x4_t* p, float32x4_t* cv, uint32_t* ov, const float* kp, const int NV)
{
	float32x4_t c[2], k;
	uint16x4_t o[2];
	k = KQ(K_C0);
	FOR(j) c[j] = vmulq_lane_f32(k, LO(p[j]), 0);
	k = KQ(K_C1);
	FOR(j) c[j] = vmlaq_lane_f32(c[j], k, LO(p[j]), 1);
	k = KQ(K_C2);
	FOR(j) c[j] = vmlaq_lane_f32(c[j], k, HI(p[j]), 0);
	k = KQ(K_C3);
	FOR(j)
	{
		c[j] = vaddq_f32(c[j], k);
		vst1q_f32((float*)(cv + j), c[j]);
		o[j] = vmovn_u32(vcagtq_f32(c[j], vdupq_lane_f32(HI(c[j]), 1)));
	}
	if(NV == 2) vst1_u8((uint8_t*)ov, vmovn_u16(vcombine_u16(o[0], o[1])));
	else vst1_lane_u32(ov, vreinterpret_u32_u8(vmovn_u16(vcombine_u16(o[0], o[0]))), 0);
}

/* pass 1 of the 0x0418 / 0x1408 batches: NV consecutive vertices (1 or 2),
 * packet at buf (B+1+3k), positions at pos (P+2k); P2: also the pass-2 data */
INLINE void ab_vertices(uint32_t* buf, uint32_t* pos, const float* k0, const int NV, const int P2, float32x4_t* cv, uint32_t* ov)
{
	const float* kp = k0;
	__asm__ volatile("" : "+r"(kp)); /* reload the constants for each group */
	int32x4_t ip[2];
	int32x2_t is[2];
	float32x4_t p[2], cl[2];
	float32x2_t q[2];
	FOR(j)
	{
		ip[j] = vld1q_s32((const int32_t*)pos + 8 * j);
		is[j] = vld1_s32((const int32_t*)pos + 8 * j + 4);
	}
	float32x4_t k = KQ(K_SC);
	const float32x2_t sc = LO(k);
	const uint32x2_t lane0 = vreinterpret_u32_f32(HI(k));
	k = KQ(K_P0);
	FOR(j)
	{
		p[j] = vmulq_lane_f32(vcvtq_f32_s32(ip[j]), sc, 0);
		cl[j] = vmulq_lane_f32(k, LO(p[j]), 0);
	}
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
		q[j] = vdup_n_f32(1.0f / vgetq_lane_f32(cl[j], 3));
#endif
	}
	k = KQ(K_MXYZ);
	FOR(j) vst1q_f32((float*)pos + 8 * j, vbslq_f32(vreinterpretq_u32_f32(k), p[j], vreinterpretq_f32_s32(ip[j])));
	k = KQ(K_RGBA);
	FOR(j)
	{
		float32x2_t st = vmul_lane_f32(vcvt_f32_s32(is[j]), sc, 1);
		st = vmul_f32(st, q[j]);
		vst1q_f32((float*)buf + 12 * j, vcombine_f32(st, vbsl_f32(lane0, q[j], HI(cl[j]))));
		vst1q_f32((float*)buf + 12 * j + 4, k);
		int32x4_t xyz = vcvtq_n_s32_f32(vmulq_lane_f32(cl[j], q[j], 0), 4);
		vst1_s32((int32_t*)buf + 12 * j + 8, vget_low_s32(xyz));
		vst1_lane_s32((int32_t*)buf + 12 * j + 10, vget_high_s32(xyz), 0);
	}
	if(P2) frustum(p, cv, ov, kp, NV);
}

/* pass 1 of the 0x2138 batch (projected ST) */
INLINE void c_vertices(uint32_t* buf, const uint32_t* pos, const float* k0, const int NV, const int P2, float32x4_t* cv, uint32_t* ov)
{
	const float* kp = k0;
	__asm__ volatile("" : "+r"(kp));
	float32x4_t p[2];
	float32x2_t z[2], r[2];
	FOR(j)
	{
		p[j] = vld1q_f32((const float*)pos + 8 * j);
		z[j] = vld1_f32((const float*)buf + 12 * j + 2);
	}
	float32x4_t k = KQ(KC_T0), k2 = KQ(KC_T1);
	FOR(j) r[j] = vmul_lane_f32(LO(k), LO(p[j]), 0);
	FOR(j) r[j] = vmla_lane_f32(r[j], HI(k), LO(p[j]), 1);
	FOR(j) r[j] = vmla_lane_f32(r[j], LO(k2), HI(p[j]), 0);
	FOR(j)
	{
		r[j] = vadd_f32(r[j], HI(k2));
		vst1_f32((float*)buf + 12 * j, vmul_lane_f32(r[j], z[j], 0));
	}
	if(P2)
	{
		/* the frustum transform reads xyz only */
		frustum(p, cv, ov, kp, NV);
	}
}

/* NEON float compare: gcc without -funsafe-math-optimizations turns
 * vcgtq_f32 into four scalar VFP compares */
#if defined(__arm__)
INLINE uint32x4_t cgtq(float32x4_t a, float32x4_t b)
{
	uint32x4_t r;
	__asm__("vcgt.f32 %q0, %q1, %q2" : "=w"(r) : "w"(a), "w"(b));
	return r;
}
#else
#define cgtq vcgtq_f32
#endif

/* 6-bit VU clip judgement of v.xyz against |v.w| (x+ x- y+ y- z+ z-),
 * as vu_clip() */
static uint32_t judge(float32x4_t v)
{
	const float32x4_t aw = vabsq_f32(vdupq_lane_f32(HI(v), 1));
	const uint32x4_t gt = vandq_u32(cgtq(v, aw), (uint32x4_t){1, 4, 16, 0});
	const uint32x4_t lt = vandq_u32(cgtq(vnegq_f32(aw), v), (uint32x4_t){2, 8, 32, 0});
	const uint32x4_t f = vorrq_u32(gt, lt);
	uint32x2_t h = vorr_u32(vget_low_u32(f), vget_high_u32(f));
	return vget_lane_u32(vpadd_u32(h, h), 0);
}

/* Fast-path conditions shared by both kinds of batch: N >= 3 (the
 * microcode's loops need it), the packet [B, B+1+3N) and the positions
 * [P, P+2N) inside VU memory and apart, qwords 1 and 49 outside both */
static int areas_ok(int32_t b, int32_t p, int32_t n)
{
	if(n < 3 || b < 0 || p < 0 || b + 1 + 3 * n > 1024 || p + 2 * n > 1024) return 0;
	if(!(b + 1 + 3 * n <= p || p + 2 * n <= b)) return 0;
#define IN(a) (((a) >= b && (a) < b + 1 + 3 * n) || ((a) >= p && (a) < p + 2 * n))
	return !IN(1) && !IN(49);
}

/* pass 2 after the vertex loop: decide each triangle from g_out, apply the
 * rejections. Returns 0 when a triangle needs the clipper (nothing written). */
static int pass2(vu_state* s, uint32_t* mem, int32_t b, int32_t p, int32_t n, int counter)
{
	/* where the rejection path saves its data: qwords v10+1..v10+8, 1021, 1022 */
	const int32_t v10 = (int16_t)(QW(20)[2] & 0xFFFF);
	if(v10 < 0 || v10 + 8 > 1020 || IN(20) || IN(1021) || IN(1022) || (v10 + 1 <= 20 && 20 <= v10 + 8)) return STAT(3), 0;
	if(v10 + 8 >= b && v10 + 1 < b + 1 + 3 * n) return STAT(3), 0;
	if(v10 + 8 >= p && v10 + 1 < p + 2 * n) return STAT(3), 0;
	static uint16_t rej[NMAX];
	int nrej = 0;
	uint32_t* xw = QW(b + 3) + 3; /* XYZ2 w (ADC) of vertex 0, then every 12 words */
	/* a vertex not yet marked (0x8010) whose triangle has a vertex outside */
	uint32_t o2 = g_out[0], o1 = g_out[1];
	const uint32_t* x = xw + 24;
	const uint32_t* og = g_out + 2;
	const uint32_t* const oe = g_out + n;
#pragma GCC unroll 3
	for(; og < oe; og++, x += 12)
	{
		const uint32_t o0 = *og;
		if((~*x & 0x8010) && (o0 | o1 | o2))
		{
			const int k = og - g_out;
			/* outside: all three vertices beyond the same plane of the 4x box? */
			const float32x4_t s4 = {4.0f, 4.0f, 1.0f, 1.0f};
			uint32x4_t gp = vdupq_n_u32(~0u), gn = gp;
			for(int i = k - 2; i <= k; i++)
			{
				float32x4_t c4 = vmulq_f32(g_c[i], s4);
				float32x4_t aw = vabsq_f32(vdupq_lane_f32(HI(c4), 1));
				gp = vandq_u32(gp, cgtq(c4, aw));
				gn = vandq_u32(gn, cgtq(vnegq_f32(aw), c4));
			}
			const uint32x4_t g = vorrq_u32(gp, gn);
			uint32x2_t a = vorr_u32(vget_low_u32(g), vget_high_u32(g));
			if(!vget_lane_u32(vpmax_u32(a, a), 0)) return STAT(4), 0;
			rej[nrej++] = (uint16_t)k;
		}
		o2 = o1, o1 = o0;
	}
	/* path of the last vertex: 0 inside, 1 marked, 2 rejected */
	const uint32_t w16 = xw[12 * (n - 1)] & 0x8010;
	const int last = w16 == 0x8010 ? 1 : nrej && rej[nrej - 1] == n - 1 ? 2 : 0;

	/* registers as the microcode leaves them */
	s->vi[1] = last == 0 ? 0 : -32752;
	s->vi[9] = last == 2 ? 0 : (int16_t)w16;
	s->vi[6] = s->vi[8] = (int16_t)(b + 1 + 3 * n);
	s->vi[7] = (int16_t)(p + 2 * n);
	/* clip flag: the last four judgements pushed (rejections push six) */
	{
		int k0 = n - 4;
		uint32_t clip = 0;
		if(k0 < 2)
		{
			k0 = 2;
			clip = judge(g_c[0]);
			clip = (clip << 6) | judge(g_c[1]);
		}
		int r = nrej;
		while(r > 0 && rej[r - 1] >= k0) r--;
		for(int k = k0; k < n; k++)
		{
			clip = (clip << 6) | judge(g_c[k]);
			if(r < nrej && rej[r] == k)
			{
				r++;
				const float32x4_t s4 = {4.0f, 4.0f, 1.0f, 1.0f};
				clip = (clip << 6) | judge(vmulq_f32(g_c[k - 2], s4));
				clip = (clip << 6) | judge(vmulq_f32(g_c[k - 1], s4));
				clip = (clip << 6) | judge(vmulq_f32(g_c[k], s4));
				clip = (clip << 6) | judge(g_c[k - 1]);
				clip = (clip << 6) | judge(g_c[k]);
			}
		}
		s->clip = clip & 0xFFFFFF;
	}
	if(!nrej) return 1;

	STAT(5);
	for(int r = 0; r < nrej; r++) xw[12 * rej[r]] = 0x8010;
	const int k = rej[nrej - 1];
	uint32_t* sv = QW(v10);
	for(int i = 0; i < 3; i++)
	{
		vst1q_f32((float*)(sv + 4 + 12 * i), vcvtq_f32_s32(vld1q_s32((const int32_t*)QW(b + 2 + 3 * (k - 2 + i)))));
		vst1q_f32((float*)(sv + 8 + 12 * i), g_c[k - 2 + i]);
	}
	uint32_t* m21 = QW(1021);
	m21[0] = (uint32_t)s->vi[counter] & 0xFFFF;
	m21[1] = (uint32_t)s->vi[2] & 0xFFFF;
	m21[2] = (uint32_t)s->vi[3] & 0xFFFF;
	m21[4] = (uint32_t)(p + 2 * k) & 0xFFFF;
	m21[5] = (uint32_t)(b + 1 + 3 * k) & 0xFFFF;
	m21[6] = (uint32_t)(b + 1 + 3 * n) & 0xFFFF;
	s->vi[10] = v10;
	s->i = 4.0f;
	return 1;
#undef IN
}

/* 0x0418 (base VI05, counter VI04) and 0x1408 (base VI04, counter VI05):
 * returns the address after the batch (0x0f28 / 0x1f18) */
static uint32_t batch_ab(vu_state* s, uint32_t* mem, const int base, const int counter, uint32_t head, uint32_t after, uint32_t p2pc)
{
	const int32_t b = (int16_t)(vgetq_lane_u32(vreinterpretq_u32_f32(s->vf[11]), 0) & 0xFFFF);
	const int32_t p = (int16_t)(b + 1 + (int16_t)(QW(1)[1] & 0xFFFF));
	const int32_t n = (int16_t)(QW(b)[0] & 0xFFFF) & 0x7FFF;
	if(!areas_ok(b, p, n)) return STAT(1), vu_slow3589(s, mem, head);
	STAT(0);
	const int32_t m49 = (int16_t)(QW(49)[0] & 0xFFFF);

	float32x4_t K[K_N] __attribute__((aligned(16)));
	K[K_SC] = vreinterpretq_f32_u32((uint32x4_t){0x3ca3d70a, 0x3ba3d70a, ~0u, 0}); /* 0.02, 0.005 as loaded by LOI */
	K[K_P0] = s->vf[2], K[K_P1] = s->vf[3], K[K_P2] = s->vf[4], K[K_P3] = s->vf[5];
	K[K_MXYZ] = vreinterpretq_f32_u32((uint32x4_t){~0u, ~0u, ~0u, 0});
	K[K_RGBA] = s->vf[10];
	K[K_C0] = s->vf[6], K[K_C1] = s->vf[7], K[K_C2] = s->vf[8], K[K_C3] = s->vf[9];
	const float* kt = (const float*)K;

	/* VF01.xy ends as the last vertex's input ST, as floats; the last 1/w */
	const float32x2_t st = vcvt_f32_s32(vld1_s32((const int32_t*)QW(p + 2 * n - 1)));
	uint32_t *vb = QW(b + 1), *vp = QW(p), *ve = vb + 12 * n;
	if(m49)
	{
		float32x4_t* cv = g_c;
		uint32_t* ov = g_out;
		for(; vb + 24 <= ve; vb += 24, vp += 16, cv += 2, ov += 2) ab_vertices(vb, vp, kt, 2, 1, cv, ov);
		if(vb < ve) ab_vertices(vb, vp, kt, 1, 1, cv, ov);
	}
	else
	{
		for(; vb + 24 <= ve; vb += 24, vp += 16) ab_vertices(vb, vp, kt, 2, 0, 0, 0);
		if(vb < ve) ab_vertices(vb, vp, kt, 1, 0, 0, 0);
	}
	const float wl = u2f(QW(b + 3 * n - 2)[3]); /* clip.w of the last vertex */

	/* GIF tag yzw: PRIM, then REGS through MAXI with VF01.zw */
	float32x4_t tag = vu_max(s->vf[1], vdupq_n_f32(u2f(0x512)));
	tag = vsetq_lane_f32(u2f(0x30024000), tag, 1);
	tag = vsetq_lane_f32(u2f(QW(b)[0]), tag, 0);
	vst1q_f32((float*)QW(b), tag);

	s->vi[base] = b;
	s->vi[1] = m49;
	s->vi[6] = (int16_t)(b + 1 + 3 * n);
	s->vi[7] = (int16_t)(p + 2 * n);
	s->vi[8] = (int16_t)(2 * n);
	s->vf[1] = vcombine_f32(st, HI(s->vf[1]));
	s->vf[11] = vextq_f32(s->vf[11], s->vf[11], 1); /* mr32 */
	s->i = u2f(0x512);
	s->q = 1.0f / wl;
	if(!m49) return after;
	if(!pass2(s, mem, b, p, n, counter)) return vu_slow3589(s, mem, p2pc);
	return after;
}

/* 0x2138 (base VI05, counter VI04): returns 0x2b48 */
static uint32_t batch_c(vu_state* s, uint32_t* mem)
{
	const int32_t b = (int16_t)(vgetq_lane_u32(vreinterpretq_u32_f32(s->vf[11]), 0) & 0xFFFF);
	const int32_t p = (int16_t)(b + 1 + (int16_t)(QW(1)[1] & 0xFFFF));
	const int32_t n = (int16_t)(QW(b)[0] & 0xFFFF) & 0x7FFF;
	if(!areas_ok(b, p, n)) return STAT(2), vu_slow3589(s, mem, 0x2138);
	STAT(0);
	const int32_t m49 = (int16_t)(QW(49)[0] & 0xFFFF);

	float32x4_t K[KC_N] __attribute__((aligned(16)));
	K[KC_T0] = vcombine_f32(vld1_f32((const float*)QW(52)), vld1_f32((const float*)QW(53)));
	K[KC_T1] = vcombine_f32(vld1_f32((const float*)QW(54)), vld1_f32((const float*)QW(55)));
	K[KC_C0] = s->vf[6], K[KC_C1] = s->vf[7], K[KC_C2] = s->vf[8], K[KC_C3] = s->vf[9];
	const float* kt = (const float*)K;

	uint32_t *vb = QW(b + 1), *vp = QW(p), *ve = vb + 12 * n;
	if(m49)
	{
		float32x4_t* cv = g_c;
		uint32_t* ov = g_out;
		for(; vb + 24 <= ve; vb += 24, vp += 16, cv += 2, ov += 2) c_vertices(vb, vp, kt, 2, 1, cv, ov);
		if(vb < ve) c_vertices(vb, vp, kt, 1, 1, cv, ov);
	}
	else
	{
		for(; vb + 24 <= ve; vb += 24, vp += 16) c_vertices(vb, vp, kt, 2, 0, 0, 0);
		if(vb < ve) c_vertices(vb, vp, kt, 1, 0, 0, 0);
	}

	s->vi[5] = b;
	s->vi[1] = m49;
	s->vi[6] = (int16_t)(b + 1 + 3 * n);
	s->vi[7] = (int16_t)(p + 2 * n);
	/* VF01.xy = the last vertex's new ST */
	s->vf[1] = vcombine_f32(vld1_f32((const float*)QW(b + 3 * n - 2)), HI(s->vf[1]));
	s->vf[11] = vextq_f32(s->vf[11], s->vf[11], 1);
	if(!m49) return 0x2b48;
	if(!pass2(s, mem, b, p, n, 4)) return vu_slow3589(s, mem, 0x2268);
	return 0x2b48;
}

INLINE void kick(vu_state* s, uint32_t* mem, int32_t vi)
{
	VU_KICK(s, (uint32_t)vi & 0xFFFF);
}

/* Run and set control. Batches of a set: 0x03e8..0x0418 (A), 0x1378..0x1408
 * (B), 0x20a8..0x2138 (C); the end of a set (GIF packets at 0x39b, the
 * set's first batch address) and every other path run in vu_slow3589 until
 * it reaches a batch head. "return" = the microcode's [E] (end of the run;
 * the next run starts at the following entry). */
void vu_prog(vu_state* s, uint32_t* mem, uint32_t entry)
{
	int32_t* vi = s->vi;
	uint32_t pc = entry;
	for(;;) switch(pc)
		{
		case 0x03e8: /* next A batch, if the counter allows */
			vi[4] = (int16_t)(vi[4] - 1);
			if(!vi[4]) { s->pad[0] = 0x0418; return; }
			/* fall through */
		case 0x0418: pc = batch_ab(s, mem, 5, 4, 0x0418, 0x0f28, 0x0600); break;
		case 0x0f28:
			if(vi[4] <= 0)
			{
				pc = vu_slow3589(s, mem, 0x0f28);
				break;
			}
			kick(s, mem, vi[5]);
			{ s->pad[0] = 0x03e8; return; }
		case 0x1f18:
			if(vi[5] <= 0)
			{
				pc = vu_slow3589(s, mem, 0x1f18);
				break;
			}
			kick(s, mem, vi[4]);
			vi[1] = vi[3] & 3;
			if(!vi[1]) { s->pad[0] = 0x13b0; return; }
			/* fall through */
		case 0x13b0:
			vi[3] &= 0xFE;
			vi[1] = vi[3] & 4;
			vi[5] = (int16_t)(vi[5] - 1);
			if(vi[1] && !vi[5]) { s->pad[0] = 0x1408; return; }
			/* fall through */
		case 0x1408: pc = batch_ab(s, mem, 4, 5, 0x1408, 0x1f18, 0x15f0); break;
		case 0x2b48:
			if(vi[4] <= 0)
			{
				pc = vu_slow3589(s, mem, 0x2b48);
				break;
			}
			kick(s, mem, vi[5]);
			vi[1] = vi[3] & 3;
			if(!vi[1]) { s->pad[0] = 0x20e0; return; }
			vi[3] &= 0xFE;
			vi[1] = vi[3] & 4;
			vi[4] = (int16_t)(vi[4] - 1);
			if(vi[1] && !vi[4]) { s->pad[0] = 0x2138; return; }
			/* fall through */
		case 0x2138: pc = batch_c(s, mem); break;
		case 0xFFFF:
#ifdef HAND_STATS
			if(getenv("HAND_STATS"))
				fprintf(stderr, "batches %ld, slow: ab %ld c %ld; pass 2 deopt: areas %ld clipper %ld; with rejections %ld\n", g_stat[0], g_stat[1], g_stat[2], g_stat[3], g_stat[4], g_stat[5]);
#endif
			return;
		default: pc = vu_slow3589(s, mem, pc); break;
		}
}
