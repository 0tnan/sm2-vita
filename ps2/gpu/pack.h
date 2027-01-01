/* VU1 group 0338 (entries 0x0288, 0x0308, 0x0338: lit triangle strips, 22 %
 * of the city's VU1 work) fed to the PS Vita GPU instead of the CPU: what the
 * bench (gpubench.c) and the Mac check (refcheck.cpp) share.
 *
 * - which batches a captured run processes (same control flow as
 *   ../vu/hand0338.c),
 * - the vertex shader constants of a batch (VU registers and memory, plus
 *   the PS2 screen -> GXM clip space mapping),
 * - the GPU vertices built from the VU memory (inputs only: the shader does
 *   the work of the microprogram),
 * - the triangle indices (the strips' ADC bit skips a triangle: the batches
 *   mix strips, quads and lone triangles),
 * - the vertices of the CPU path (the microprogram's GIF packet, converted).
 *
 * C99 (Vita, gcc) and C++ (Mac check, clang++). */
#pragma once
#include <stdint.h>
#include <string.h>

/* ---- captures (../vu/check.c layout; runs kept without the microcode) --- */
typedef struct { uint32_t vf[32][4], acc[4], vi[16], q, i, p, r, clip, mac, status, top, itop, pad[7]; } cap_regs;
typedef struct
{
	uint32_t addr, nkick, cycles, pad;
	uint32_t kicks[60];
	cap_regs in, out;
	uint8_t micro[16384], memIn[16384], memOut[16384];
} cap_t;
typedef struct
{
	uint32_t addr, nkick, cycles, pad;
	uint32_t kicks[60];
	cap_regs in, out;
	uint32_t memIn[4096] __attribute__((aligned(16)));
	uint32_t memOut[4096];
} run_t;

/* ---- PS2 screen ----------------------------------------------------------
 * GS coordinates of the visible picture: 640 wide around X = 2048 (the
 * captured vertices span 1709..2370), 448 lines around Y = 2048 (assumed:
 * PAL could be 512). Z: integer, larger is nearer (16-bit range here). */
#define PS2_X0 1728.0f
#define PS2_W 640.0f
#define PS2_Y0 1824.0f
#define PS2_H 448.0f
#define PS2_ZS (1.0f / 65536.0f)

/* ---- batches of a run ---------------------------------------------------- */
typedef struct
{
	int run;    /* index in the capture list */
	int b, p, n; /* GIF tag qword, position area, vertex count */
} batch_t;

static inline int32_t s16_(uint32_t v) { return (int16_t)(v & 0xFFFF); }

/* batch addresses of one run, in order (at most 8) */
static int run_batches(const run_t* c, int32_t* bl)
{
	const uint32_t* mem = c->memIn;
	int32_t vi01 = s16_(c->in.vi[1]), vi02 = s16_(c->in.vi[2]), vi03 = s16_(c->in.vi[3]), vi04;
	uint32_t vf18[4];
	memcpy(vf18, c->in.vf[18], 16);
	int nb = 0;
	switch(c->addr)
	{
	case 0x0288:
		vi01 = s16_(mem[4]);
		vi02 = 1;
		goto init;
	case 0x0308: goto next;
	case 0x0338: goto run;
	default: return 0;
	}
again:
	vi02 = 0;
init:
	vi04 = s16_(3 - vi01);
	memcpy(vf18, mem, 16);
	vi03 = vi04 >= 0 ? vi01 : 3;
	if(vi02 != 1) return nb;
next:
	vi03 = s16_(vi03 - 1);
	if(vi03 == 0) return nb;
run:
	vi02 = s16_(vf18[0]);
	if(nb < 8) bl[nb++] = vi02 & 0x3FF;
	{
		uint32_t t = vf18[0];
		vf18[0] = vf18[1], vf18[1] = vf18[2], vf18[2] = vf18[3], vf18[3] = t;
	}
	if(vi03 > 0) return nb;
	vi02 = 1;
	vi01 = s16_(vi01 - 3);
	if(vi01 > 0) goto again;
	return nb;
}

static void batch_info(const run_t* c, int run, int32_t b, batch_t* bt)
{
	bt->run = run;
	bt->b = b & 0x3FF;
	bt->n = s16_(c->memIn[bt->b * 4]) & 0x7FFF;
	bt->p = s16_(b + 1 + s16_(c->memIn[4 + 1])) & 0x3FF;
}

/* ---- vertex shader constants (22 float4, see vs_light.inc) -------------- */
enum
{
	G_SC,              /* vf11.w (position scale), vf12.w (ST scale), 1/124, 0 */
	G_HC,              /* vf13.x, vf13.y (height bounds), vf05.y (height offset), vf02.w (colour max) */
	G_P0, G_P1, G_P2, G_P3, /* projection to GS screen space, vf06..vf09 */
	G_N0, G_N1, G_N2,  /* normal transform, vf02..vf04 */
	G_L0, G_L1, G_L2,  /* 4 light directions by component, VU memory 30..32 */
	G_G0, G_G1, G_G2,  /* height gradient: vf15, vf17, vf16 */
	G_C0, G_C1, G_C2, G_C3, /* light colours, memory 34..37 */
	G_AMB,             /* memory 33 */
	G_VP,              /* GS screen -> clip space: x' = x ax + w bx, y' = y ay + w by */
	G_Z,               /* depth: (unused), vf10.x * 16 (Z in 12.4), 1/65536 (Z -> 0..1) */
	G_N
};

static inline float bits_f(uint32_t u)
{
	float f;
	memcpy(&f, &u, 4);
	return f;
}

static void gs_to_clip(float* vp)
{
	vp[0] = 2.0f / PS2_W;
	vp[1] = -(PS2_X0 * 2.0f / PS2_W + 1.0f);
	vp[2] = -2.0f / PS2_H;
	vp[3] = PS2_Y0 * 2.0f / PS2_H + 1.0f;
}

static void batch_consts(const run_t* c, float* K /* G_N * 4 */)
{
	const uint32_t(*vf)[4] = c->in.vf;
	const float* mf = (const float*)c->memIn;
#define V(r, l) bits_f(vf[r][l])
#define Q4(dst, src) memcpy(K + 4 * (dst), (src), 16)
	float sc[4] = {V(11, 3), V(12, 3), bits_f(0x3c042108) /* 1/124 as the microcode loads it */, 0.0f};
	float hc[4] = {V(13, 0), V(13, 1), V(5, 1), V(2, 3)};
	Q4(G_SC, sc);
	Q4(G_HC, hc);
	for(int k = 0; k < 4; k++) Q4(G_P0 + k, vf[6 + k]);
	for(int k = 0; k < 3; k++) Q4(G_N0 + k, vf[2 + k]);
	for(int k = 0; k < 3; k++) Q4(G_L0 + k, mf + 4 * (30 + k));
	Q4(G_G0, vf[15]);
	Q4(G_G1, vf[17]);
	Q4(G_G2, vf[16]);
	for(int k = 0; k < 4; k++) Q4(G_C0 + k, mf + 4 * (34 + k));
	Q4(G_AMB, mf + 4 * 33);
	gs_to_clip(K + 4 * G_VP);
	float z[4] = {0.0f, V(10, 0) * 16.0f, PS2_ZS, 0.0f};
	Q4(G_Z, z);
#undef V
#undef Q4
}

/* ---- GPU path: vertices straight from the VU memory inputs -------------- */
typedef struct
{
	float pos[3];   /* integer position as float (the VIF unpacked it to 32 bits) */
	int16_t st[2];  /* integer ST */
	uint8_t nrm[4]; /* normal, 0..248 (w unused) */
	uint8_t col[4]; /* colour, 0..128 (w unused) */
} vtx_b;

#if defined(__ARM_NEON) || defined(__ARM_NEON__)
#include <arm_neon.h>
static inline void prep_vertex(const uint32_t* stn /* B+1+3k */, const uint32_t* pc /* P+2k */, vtx_b* o)
{
	int32x4_t ip = vld1q_s32((const int32_t*)pc), ic = vld1q_s32((const int32_t*)pc + 4);
	int32x4_t is = vld1q_s32((const int32_t*)stn), in = vld1q_s32((const int32_t*)stn + 4);
	float32x4_t fp = vcvtq_f32_s32(ip);
	int16x4_t st = vmovn_s32(is);
	uint8x8_t nc = vmovn_u16(vcombine_u16(vmovn_u32(vreinterpretq_u32_s32(in)), vmovn_u32(vreinterpretq_u32_s32(ic))));
	float* f = o->pos;
	vst1_f32(f, vget_low_f32(fp));
	vst1q_lane_f32(f + 2, fp, 2);
	vst1_lane_s32((int32_t*)o->st, vreinterpret_s32_s16(st), 0);
	vst1_u8(o->nrm, nc);
}
#else
static inline void prep_vertex(const uint32_t* stn, const uint32_t* pc, vtx_b* o)
{
	for(int l = 0; l < 3; l++) o->pos[l] = (float)(int32_t)pc[l];
	o->st[0] = (int16_t)stn[0], o->st[1] = (int16_t)stn[1];
	for(int l = 0; l < 4; l++) o->nrm[l] = (uint8_t)stn[4 + l], o->col[l] = (uint8_t)pc[4 + l];
}
#endif

static void prep_batch(const uint32_t* mem, const batch_t* bt, vtx_b* o)
{
	for(int k = 0; k < bt->n; k++)
		prep_vertex(mem + ((bt->b + 1 + 3 * k) & 0x3FF) * 4, mem + ((bt->p + 2 * k) & 0x3FF) * 4, o + k);
}

/* triangles of a batch: vertex k ends one unless its ADC bit (bit 15 of
 * XYZ2.w, kept from the input) is set. Returns the index count. */
static int batch_indices(const uint32_t* mem, const batch_t* bt, uint16_t base, uint16_t* o)
{
	int m = 0;
	for(int k = 2; k < bt->n; k++)
		if(!(mem[((bt->b + 3 + 3 * k) & 0x3FF) * 4 + 3] & 0x8000))
		{
			o[m++] = (uint16_t)(base + k - 2);
			o[m++] = (uint16_t)(base + k - 1);
			o[m++] = (uint16_t)(base + k);
		}
	return m;
}

/* ---- CPU path: the microprogram's GIF packet as GPU vertices ------------ */
typedef struct
{
	float xyz[3];   /* GS screen X, Y (pixels) and Z */
	float stq[3];   /* S*q, T*q, q */
	uint8_t rgba[4];
} vtx_a;

static void conv_batch(const uint32_t* mem /* after the microprogram */, const batch_t* bt, vtx_a* o)
{
	for(int k = 0; k < bt->n; k++)
	{
		const uint32_t* q = mem + ((bt->b + 1 + 3 * k) & 0x3FF) * 4;
		const int32_t* x = (const int32_t*)mem + ((bt->b + 3 + 3 * k) & 0x3FF) * 4;
		o[k].xyz[0] = (float)x[0] * (1.0f / 16.0f);
		o[k].xyz[1] = (float)x[1] * (1.0f / 16.0f);
		o[k].xyz[2] = (float)(uint32_t)x[2];
		memcpy(o[k].stq, q, 12);
		for(int l = 0; l < 4; l++) o[k].rgba[l] = (uint8_t)q[4 + l];
	}
}

/* constants of the CPU path's shader (vs_copy.inc) */
static void copy_consts(float* K /* 8 */)
{
	gs_to_clip(K);
	K[4] = PS2_ZS, K[5] = K[6] = K[7] = 0.0f;
}
