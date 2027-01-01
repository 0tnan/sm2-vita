/* The three programs of VU0, without what nothing reads after them: is a sphere in the field of view (0x0000, 0x0800),
 * is it behind one of the large buildings (0x08b0). The game takes vi15 of the first one (0051F41C), vi1 of the second
 * and vi1 and vi5 of the third (003D3D30), and no register of vectors.
 *
 * Only signs are wanted. NEON rounds to nearest where the PS2 cuts toward zero: with m, the sum of the terms without
 * their signs, the two results are less than 8 * 2^-23 * m apart. A sign is sure when the number is further from zero than
 * 2^-19 * m. When one that counts is not, these functions return 0, and the exact program does it all. */
#ifndef VU0_FAST_H
#define VU0_FAST_H
#include <arm_neon.h>

/* 4 bytes for the signs (0xFF: less than zero), then 4 (0xFF: sure) */
static inline __attribute__((always_inline)) uint8x8_t vu0_judge(float32x4_t v, float32x4_t m)
{
	uint32x4_t sure = vcagtq_f32(v, vmulq_n_f32(m, 0x1p-19f));
	int32x4_t less = vshrq_n_s32(vreinterpretq_s32_f32(v), 31);
	return vmovn_u16(vcombine_u16(vmovn_u32(vreinterpretq_u32_s32(less)), vmovn_u32(sure)));
}

#define VU0_ROW(n) vld1q_f32((const float*)mem + 4 * (n))
/* row n * x + row n+1 * y + row n+2 * z + row n+3, and the same without signs, both added to what they hold */
#define VU0_SUM(v, m, n) \
	do \
	{ \
		const float32x4_t r0 = VU0_ROW(n), r1 = VU0_ROW((n) + 1), r2 = VU0_ROW((n) + 2), r3 = VU0_ROW((n) + 3); \
		v = vmlaq_lane_f32(v, r0, vget_low_f32(p), 0); \
		m = vmlaq_lane_f32(m, vabsq_f32(r0), vget_low_f32(a), 0); \
		v = vmlaq_lane_f32(v, r1, vget_low_f32(p), 1); \
		m = vmlaq_lane_f32(m, vabsq_f32(r1), vget_low_f32(a), 1); \
		v = vmlaq_lane_f32(v, r2, vget_high_f32(p), 0); \
		m = vmlaq_lane_f32(m, vabsq_f32(r2), vget_high_f32(a), 0); \
		v = vaddq_f32(v, r3); \
		m = vaddq_f32(m, vabsq_f32(r3)); \
	} while(0)

static inline __attribute__((always_inline)) int vu0_fast_0000(ee_state* s, const uint32_t* mem)
{
	const float32x4_t p = VU0_ROW(12), a = vabsq_f32(p), r = vld1q_dup_f32((const float*)mem + 52), ra = vabsq_f32(r);
	float32x4_t v = r, m = ra;
	VU0_SUM(v, m, 0);
	uint64_t j = vget_lane_u64(vreinterpret_u64_u8(vu0_judge(v, m)), 0);
	uint32_t less = (uint32_t)j, sure = (uint32_t)(j >> 32);
	if(less & sure)
	{
		s->vi[15] = 0xFFFF;
		return 1;
	}
	if(sure != 0xFFFFFFFFu) return 0;
	/* x and y: + r, outside; z and w: - r, across */
	static const uint32_t signs[4] __attribute__((aligned(16))) = {0, 0, 0x80000000u, 0x80000000u};
	float32x4_t v1 = vreinterpretq_f32_u32(veorq_u32(vreinterpretq_u32_f32(r), vld1q_u32(signs))), m1 = ra, v2 = vnegq_f32(r), m2 = ra;
	VU0_SUM(v1, m1, 4);
	VU0_SUM(v2, m2, 8);
	uint8x8_t j1 = vu0_judge(v1, m1), j2 = vu0_judge(v2, m2);
	j = vget_lane_u64(vreinterpret_u64_u8(j1), 0);
	less = (uint32_t)j, sure = (uint32_t)(j >> 32);
	if(less & sure & 0xFFFF)
	{
		s->vi[15] = 0xFFFF;
		return 1;
	}
	if((sure & 0xFFFF) != 0xFFFF) return 0;
	if(less & sure)
	{
		s->vi[15] = 1;
		return 1;
	}
	if(sure != 0xFFFFFFFFu) return 0;
	j = vget_lane_u64(vreinterpret_u64_u8(j2), 0);
	less = (uint32_t)j, sure = (uint32_t)(j >> 32);
	if(less & sure)
	{
		s->vi[15] = 1;
		return 1;
	}
	if(sure != 0xFFFFFFFFu) return 0;
	s->vi[15] = 0;
	return 1;
}

static inline __attribute__((always_inline)) int vu0_fast_0800(ee_state* s, const uint32_t* mem)
{
	const float32x4_t p = vld1q_f32(s->vf[1].f), a = vabsq_f32(p);
	float32x4_t v = vdupq_lane_f32(vget_high_f32(p), 1), m = vdupq_lane_f32(vget_high_f32(a), 1);
	VU0_SUM(v, m, 128);
	const uint64_t j = vget_lane_u64(vreinterpret_u64_u8(vu0_judge(v, m)), 0);
	const uint32_t less = (uint32_t)j, sure = (uint32_t)(j >> 32);
	if(less & sure) s->vi[1] = 0;
	else if(sure == 0xFFFFFFFFu) s->vi[1] = 1;
	else return 0;
	return 1;
}

static inline __attribute__((always_inline)) int vu0_fast_08b0(ee_state* s, const uint32_t* mem)
{
	const float32x4_t p = vld1q_f32(s->vf[1].f), a = vabsq_f32(p);
	const float32x4_t r = vdupq_lane_f32(vget_high_f32(p), 1), ra = vdupq_lane_f32(vget_high_f32(a), 1);
	int count = (int16_t)s->vi[5];
	if(count > 24) return 0; /* beyond, the address goes round the memory */
	for(int at = 132; --count >= 0; at += 5)
	{
		float32x4_t v = r, m = ra;
		VU0_SUM(v, m, at);
		const uint64_t j = vget_lane_u64(vreinterpret_u64_u8(vu0_judge(v, m)), 0);
		const uint32_t less = (uint32_t)j, sure = (uint32_t)(j >> 32);
		if(~less & sure) continue;
		if(sure != 0xFFFFFFFFu) return 0;
		/* in front of none of the four sides: and of the fifth plane? */
		const float32x4_t q = VU0_ROW(at + 4);
		const float32x4_t one = vsetq_lane_f32(1.0f, p, 3);
		const float32x4_t t = vmulq_f32(q, one), ta = vabsq_f32(t);
		float32x2_t h = vadd_f32(vget_low_f32(t), vget_high_f32(t)), ha = vadd_f32(vget_low_f32(ta), vget_high_f32(ta));
		h = vadd_f32(vpadd_f32(h, h), vget_low_f32(r));
		ha = vadd_f32(vpadd_f32(ha, ha), vget_low_f32(ra));
		const float d = vget_lane_f32(h, 0), da = vget_lane_f32(ha, 0) * 0x1p-19f;
		if(d > da) continue;
		if(!(d < -da)) return 0;
		s->vi[1] = 1;
		s->vi[5] = (uint16_t)count;
		return 1;
	}
	s->vi[1] = 0;
	s->vi[5] = (uint16_t)count;
	return 1;
}
#endif
