/* SM2 VU1 programs 0x0268, 0x02e8 and 0x0318 (auto/0268_6ba3c0d1, auto/02e8_60030e1e): triangle strips under one light
 * colour. The same skeleton and the same places in memory as hand0338.c, 0x20 lower, with less to do:
 *   p = itof(pos) * vf07.w, clip = vf02..vf05 * p, q = 1/clip.w, XYZ = clip*q with z scaled by vf06.x,
 *   ST = itof(st) * vf08.w * q, colour = clamp(vf09 * itof(colour), 0, vf06.w), alpha = vf10.w
 * (read with vuexpr.py). A run has one batch at most. Here only for the GPU, with the constants that make GS_MESH_VS do
 * this; when it cannot be, the automatic translation does the run.
 *
 * Written back: VI01..VI07, VF11 (ring of the batches), I. The rest (vf07.xyz, vf08.xyz, vf10.xyz, vf12..vf17, MAC) is read
 * by no program that starts at 0, nor by these before they write it. */
#include "vu_rt.h"

#define QW(a) (mem + (((a) & 0x3FF) << 2))
#define LANE(r, l) vgetq_lane_f32(s->vf[r], l)

extern int g_hostMeshPause; /* vu1_mesh.cpp */
int vu_mesh(vu_state* s, const uint32_t* mem, int32_t b, int32_t p, int32_t count, const float* constants);
void vu_auto_0268_6ba3c0d1(vu_state*, uint32_t*, uint32_t);
void vu_auto_02e8_60030e1e(vu_state*, uint32_t*, uint32_t);

void vu_mesh_constants0268(const vu_state* s, const uint32_t* mem, float32x4_t* K)
{
	const float32x4_t zero = vdupq_n_f32(0);
	K[0] = (float32x4_t){LANE(7, 3), LANE(8, 3), 1.0f / 124, LANE(6, 0) * 16.0f};
	K[1] = vsetq_lane_f32(LANE(6, 3), zero, 3);
	K[2] = s->vf[2], K[3] = s->vf[3], K[4] = s->vf[4], K[5] = s->vf[5];
	for(int i = 6; i < 22; i++) K[i] = zero;
	K[12] = s->vf[9];
	K[19] = vsetq_lane_f32((float)(vgetq_lane_u32(vreinterpretq_u32_f32(s->vf[10]), 3) & 0xFF), zero, 3);
}

void vu_hand0268(vu_state* s, uint32_t* mem, uint32_t entry)
{
	int32_t vi01 = s->vi[1], vi03 = s->vi[3];
	float32x4_t vf11 = s->vf[11];
	if(g_hostMeshPause) goto no;
	switch(entry)
	{
	case 0x0268:
		vi01 = (int16_t)(QW(1)[0] & 0xFFFF);
		vf11 = vld1q_f32((const float*)QW(0));
		vi03 = vi01 <= 3 ? vi01 : 3;
		/* fall through */
	case 0x02e8:
		vi03 = (int16_t)(vi03 - 1);
		if(vi03 == 0) goto no; /* no batch in this run */
		/* fall through */
	case 0x0318: break;
	default: goto no;
	}
	const int32_t b = (int16_t)(vgetq_lane_u32(vreinterpretq_u32_f32(vf11), 0) & 0xFFFF);
	const int32_t n = QW(b)[0] & 0x7FFF, p = (int16_t)(b + 1 + (int16_t)(QW(1)[1] & 0xFFFF));
	float32x4_t K[22] __attribute__((aligned(16)));
	vu_mesh_constants0268(s, mem, K);
	if(!vu_mesh(s, mem, b, p, n, (const float*)K)) goto no;

	QW(b)[1] = 0x30024000;
	for(int i = 2; i < 4; i++)
	{
		const int32_t f = i == 2 ? vgetq_lane_s32(vreinterpretq_s32_f32(s->vf[1]), 2) : vgetq_lane_s32(vreinterpretq_s32_f32(s->vf[1]), 3);
		QW(b)[i] = f > 0x512 ? f : 0x512;
	}
	s->i = vu_f(0x512);
	s->vi[4] = s->vi[5] = (int16_t)(b + 1 + 3 * n);
	s->vi[6] = (int16_t)(p + 2 * n);
	s->vi[7] = (int16_t)(2 * n);
	vf11 = vextq_f32(vf11, vf11, 1); /* mr32: (y, z, w, x) */
	int32_t vi02 = b;
	s->pad[0] = 0x02e8;
	if(vi03 <= 0)
	{
		vi02 = 1;
		if(vi01 == 1) vi02 = 0x13; /* two kicks of an empty packet */
		vi01 = (int16_t)(vi01 - 3);
		if(vi01 > 0)
		{
			vi02 = 0;
			vf11 = vld1q_f32((const float*)QW(0));
			vi03 = vi01 <= 3 ? vi01 : 3;
			s->vi[4] = 1;
		}
		else s->pad[0] = 0x0650;
	}
	s->vf[11] = vf11;
	s->vi[1] = vi01, s->vi[2] = vi02, s->vi[3] = vi03;
	return;
no:
	(entry == 0x0268 ? vu_auto_0268_6ba3c0d1 : vu_auto_02e8_60030e1e)(s, mem, entry);
}
