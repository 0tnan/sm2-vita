/* VU1 program 0x0298 (upright boxes, 12.7 % of the city's VU1 work) on the
 * PS Vita GPU: what the bench (gpubench.c) and the Mac check
 * (refcheck0298.cpp) share. See ../vu/hand0298.c for what the program does.
 *
 * GPU version: one instanced draw per run. Stream 0 is a 12-vertex template
 * (which corner, which face, which S), stream 1 the run's box list read
 * straight from VU memory (4 qwords per box, stride 64): the CPU only
 * writes the run's constants. The vertex shader (vs_box.inc) redoes per
 * vertex what the microprogram does per box: distance cull, which faces
 * look at the camera, the corner, projection, colour, fog, ST, and the
 * clip test of the 8 corners (a box with a corner outside is not drawn).
 *
 * Needs pack.h (capture layout, PS2 screen, vtx_a). */
#pragma once
#include "pack.h"

/* box list of a run: header qword at vi02 (z = box count), boxes after it */
static int box_list(const run_t* c, int* first /* qword */)
{
	int h = (int)(c->in.vi[2] & 0xFFFF);
	*first = (h + 1) & 0x3FF;
	return s16_(c->memIn[(h & 0x3FF) * 4 + 2]);
}

/* ---- vertex shader constants (23 float4, see vs_box.inc) ---------------- */
enum
{
	B_M0, B_M1, B_M2, B_M3, /* view-projection rows (qwords 1013..1016) */
	B_VS, B_VO,             /* screen: VS * w + VO * clip (qwords 16, 1012) */
	B_N0, B_N1,             /* normal transform (qwords 30, 32) */
	B_L0, B_L1, B_L2, B_L3, /* lights (vf04..vf07) */
	B_GK, B_G0,             /* height gradient: G0 + GK * min(y, ymax) (qwords 1017, 1018) */
	B_FOGC, B_TOP,          /* fog colour (vf03), top colour (vf10, integers) */
	B_CAM,                  /* camera (vf09) */
	B_TS,                   /* texture scales (vf08), w: S offset scale (qword 1017.w) */
	B_FN,                   /* (min distance^2 (qword 48.x), near distance^2 (vf01.y), near depth scale (48.z), depth weight of the fog distance (vf02.x)) */
	B_FOG,                  /* (fog start (47.x), fog scale (47.y), fog max (47.w), ymax (1018.w)) */
	B_SC,                   /* (orientation scale, t0, 0, 0): the microcode's I constants */
	B_VP, B_Z,              /* PS2 screen -> clip space (as pack.h), (0, 0, 1/65536, 0) */
	B_N
};

static void box_consts(const run_t* c, float* K /* B_N * 4 */)
{
	const uint32_t(*vf)[4] = c->in.vf;
	const float* m = (const float*)c->memIn;
#define Q4(dst, src) memcpy(K + 4 * (dst), (src), 16)
#define MQ(q) (m + 4 * (q))
	for(int k = 0; k < 4; k++) Q4(B_M0 + k, MQ(1013 + k));
	Q4(B_VS, MQ(16));
	Q4(B_VO, MQ(1012));
	Q4(B_N0, MQ(30));
	Q4(B_N1, MQ(32));
	for(int k = 0; k < 4; k++) Q4(B_L0 + k, vf[4 + k]);
	Q4(B_GK, MQ(1017));
	Q4(B_G0, MQ(1018));
	Q4(B_FOGC, vf[3]);
	for(int l = 0; l < 4; l++) K[4 * B_TOP + l] = (float)(vf[10][l] & 0xFF); /* bits the GS keeps */
	Q4(B_CAM, vf[9]);
	Q4(B_TS, vf[8]);
	K[4 * B_TS + 3] = MQ(1017)[3];
	float fn[4] = {MQ(48)[0], bits_f(vf[1][1]), MQ(48)[2], bits_f(vf[2][0])};
	float fog[4] = {MQ(47)[0], MQ(47)[1], MQ(47)[3], MQ(1018)[3]};
	float sc[4] = {bits_f(0x38000080u), bits_f(0xbe4ccccdu), 0.0f, 0.0f};
	Q4(B_FN, fn);
	Q4(B_FOG, fog);
	Q4(B_SC, sc);
	gs_to_clip(K + 4 * B_VP);
	float z[4] = {0.0f, 0.0f, PS2_ZS, 0.0f};
	Q4(B_Z, z);
#undef Q4
#undef MQ
}

/* ---- the 12-vertex template (stream 0) ------------------------------------
 * sel: a side (0: the one facing the camera, else +-1), b side (same), top
 * (0/1), face (0: a side, 1: b side, 2: top); st: which S (s0..s3), one-hot.
 * Same slots as the microprogram's packet: 0-3 face on the camera's side of
 * a, 4-7 face on the camera's side of b, 8-11 the top; each 4 vertices a
 * strip. */
typedef struct
{
	int8_t sel[4], st[4];
} vtx_t;
static const vtx_t BOX_TEMPLATE[12] = {
	{{0, 1, 0, 0}, {1, 0, 0, 0}},  {{0, 1, 1, 0}, {1, 0, 0, 0}},  {{0, -1, 0, 0}, {0, 1, 0, 0}}, {{0, -1, 1, 0}, {0, 1, 0, 0}},
	{{-1, 0, 0, 1}, {0, 0, 1, 0}}, {{-1, 0, 1, 1}, {0, 0, 1, 0}}, {{1, 0, 0, 1}, {0, 0, 0, 1}},  {{1, 0, 1, 1}, {0, 0, 0, 1}},
	{{-1, 1, 1, 2}, {0, 0, 0, 0}}, {{1, 1, 1, 2}, {0, 0, 0, 0}},  {{-1, -1, 1, 2}, {0, 0, 0, 0}}, {{1, -1, 1, 2}, {0, 0, 0, 0}},
};
/* 2 triangles per strip, 3 strips */
static const uint16_t BOX_INDICES[18] = {0, 1, 2, 1, 2, 3, 4, 5, 6, 5, 6, 7, 8, 9, 10, 9, 10, 11};

/* ---- CPU path: a box's packet (12 vertices: ST, RGBA, XYZ2) as vertices
 * and triangles (a vertex ends a triangle unless its ADC bit is set) ------- */
static int box_packet(const uint32_t* mem, int pk /* qword */, uint16_t base, vtx_a* o, uint16_t* idx)
{
	int m = 0;
	for(int k = 0; k < 12; k++)
	{
		const uint32_t* q = mem + ((pk + 1 + 3 * k) & 0x3FF) * 4;
		const int32_t* x = (const int32_t*)mem + ((pk + 3 + 3 * k) & 0x3FF) * 4;
		o[k].xyz[0] = (float)x[0] * (1.0f / 16.0f);
		o[k].xyz[1] = (float)x[1] * (1.0f / 16.0f);
		o[k].xyz[2] = (float)(uint32_t)x[2];
		memcpy(o[k].stq, q, 12);
		for(int l = 0; l < 4; l++) o[k].rgba[l] = (uint8_t)q[4 + l];
		if(k >= 2 && !(x[3] & 0x8000))
		{
			idx[m++] = (uint16_t)(base + k - 2);
			idx[m++] = (uint16_t)(base + k - 1);
			idx[m++] = (uint16_t)(base + k);
		}
	}
	return m;
}
