/* SM2 GPU bench (PS Vita): VU1 group 0338 (lit triangle strips, 22 % of the
 * city's VU1 work) done by the Vita's GPU in a vertex shader, against the
 * CPU path (the microprogram on the CPU, its GIF packet drawn as is), and a
 * first measure of the GPU itself.
 *
 *  1. captures: ux0:data/sm2vu/caps-0338/0288/0308.bin (already there for
 *     the VU1 bench); results: ux0:data/sm2gpu/result.txt, line by line.
 *  2. CPU path: ../vu/hand0338.c runs every captured batch on the CPU
 *     (checked against Play!), its packet becomes GPU vertices (vtx_a).
 *  3. GPU path: vertices taken from the VU memory inputs (vtx_b, pack.h),
 *     constants per batch, vertex shader vs_light (compiled here by the
 *     system's shader compiler, ur0:data/libshacccg.suprx).
 *  4. check: the captured batches drawn both ways at 960x544, pixels compared
 *     (vertex colour only: strict; then with a texture, shown on screen).
 *  5. timing at 480x272, 640x368, 720x408, 960x544: a frame of the group
 *     (the captures 4 times: 11 204 vertices, 300 draws, about a city frame),
 *     CPU time to submit it, GPU time, with and without pixels; empty scene
 *     and full-screen layers for the GPU's fill rate.
 *  6. TRIANGLE: GPU image, SQUARE: CPU image, CIRCLE: text, START: quit.
 *
 * Version 2 (after the first run, result-vita-2026-11-27.txt):
 *  - vs_light rounds X, Y, Z like the microprogram (12.4, truncated): edges
 *    and depths now match the CPU path (Mac replay: 4 pixels differ, not 794);
 *  - the CPU-side preparation is timed several ways (straight into the
 *    GPU's uncached memory as before, into cached memory then copied by NEON
 *    blocks, part by part, with the VU memory hot), the best one counts;
 *  - pixels: fs_tex = texture x colour (GS MODULATE) with a 256x256 texture,
 *    8-bit palette (as most of the game's) or 32-bit, bilinear; fills: 1 and
 *    4 opaque layers (4 at increasing depth: the tile GPU's hidden surface
 *    removal), 4 blended layers, 4 additive untextured layers.
 *
 * Version 3 (after result-vita-2026-11-27b.txt: textured check 5.6 % off on
 * the Vita, 0.6 % in the Mac replay; vertex colours alone 0.03 %): vs_light
 * hands over S*q, T*q, q with w = 1, like the CPU path and the GS, instead
 * of S, T with the GPU's perspective correction; both textured images are
 * saved for a pixel comparison.
 *
 * Version 4 (after result-vita-2026-11-27c.txt): two new parts.
 *  - VU1 program 0x0298 (upright boxes, 12.7 % of the VU1) on the GPU: one
 *    instanced draw per run, a 12-vertex template and the run's box list
 *    read straight from (GPU-visible) VU memory, vertex shader vs_box
 *    (pack0298.h; Mac check refcheck0298.cpp: every vertex identical to
 *    hand0298). CPU path: hand0298, its packets caught at each XGKICK and
 *    drawn as is. Check images, CPU and GPU time at 960x544.
 *  - A city frame's GS work, synthetic (counts of NOTES.md, steps 2-3):
 *    26 x (256x256 target, display), ~910 draws, 3.3 M display pixels at
 *    the PS2's size (31 % opaque, 69 % blended, 3 full-screen blends of the
 *    256x256 target) and 5 M pixels of flat additive quads in the 256x256
 *    target; the display depth kept across the changes (force load/store).
 *    Measured with the 52 changes, with the same draws in 2 scenes, and the
 *    52 changes alone, at the 4 resolutions.
 *  The 0338 part only keeps its checks and its 960x544 timings. */
#include <arm_neon.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <malloc.h>
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/gxm.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/shacccg.h>
#include "vu_rt.h"
#include "pack.h"
#include "pack0298.h"
#include "shaders.h"
#include "facade.h"
#include "font.h"

void vu_hand0338(vu_state*, uint32_t*, uint32_t);
void run_hand0298(const uint32_t vf[32][4], const uint32_t vi[16], uint32_t* mem, uint32_t addr);
void on_kick(void* s, uint32_t* mem, int32_t pk);

#define CAPS_DIR "ux0:data/sm2vu/"
#define OUT_DIR "ux0:data/sm2gpu/"
#define SHACCCG "ur0:data/libshacccg.suprx"
#define COPIES 4      /* captured batches per bench frame */
#define NF 30         /* frames per measure */
#define CPP_0338 5.13 /* CPU cycles per VU pair of group 0338 on the Vita (s0338, result-vita-2026-11-27b.txt) */
#define PAIRS_LO 1.7e6
#define PAIRS_HI 2.0e6
#define SHARE_0338 0.223
#define COPIES298 3   /* captured runs of 0x0298 per bench frame */
#define CPP_0298 6.29 /* s0298 on the Vita, result-vita-2026-11-27b.txt */
#define SHARE_0298 0.127

int _newlib_heap_size_user = 64 * 1024 * 1024;

/* ---- text screen (as the VU1 bench) -------------------------------------- */
#define SCREEN_W 960
#define SCREEN_H 544
#define COLS 80
#define ROWS 22
#define WHITE 0xFFFFFFFF
#define GREEN 0xFF60E060
#define RED 0xFF6060FF
#define GREY 0xFFB0B0B0
#define YELLOW 0xFF40E0F0
static uint32_t* g_fb;
static char g_lines[ROWS][COLS + 1];
static uint32_t g_colors[ROWS];
static int g_nlines;
static FILE* g_result;
static int g_mhz;

static void draw_line(int row, const char* s, uint32_t color)
{
	uint32_t* base = g_fb + (row * 24 + 8) * SCREEN_W;
	for(int y = 0; y < 24; y++)
		for(int x = 0; x < SCREEN_W; x++) base[y * SCREEN_W + x] = 0xFF201810;
	for(int c = 0; s[c] && c < COLS; c++)
	{
		unsigned ch = (unsigned char)s[c];
		if(ch < 32 || ch > 126) ch = '?';
		const unsigned short* g = font12x24[ch - 32];
		for(int y = 0; y < 24; y++)
			for(int x = 0; x < 12; x++)
				if(g[y] >> (11 - x) & 1) base[y * SCREEN_W + c * 12 + x] = color;
	}
}
static void say(uint32_t color, const char* fmt, ...)
{
	char buf[COLS + 1];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if(g_nlines == ROWS)
	{
		memmove(g_lines[0], g_lines[1], sizeof(g_lines[0]) * (ROWS - 1));
		memmove(&g_colors[0], &g_colors[1], sizeof(g_colors[0]) * (ROWS - 1));
		g_nlines--;
	}
	memcpy(g_lines[g_nlines], buf, sizeof(buf));
	g_colors[g_nlines++] = color;
	for(int r = 0; r < g_nlines; r++) draw_line(r, g_lines[r], g_colors[r]);
}
static void logf_(const char* fmt, ...)
{
	if(!g_result) return;
	va_list ap;
	va_start(ap, fmt);
	vfprintf(g_result, fmt, ap);
	va_end(ap);
	fputc('\n', g_result);
	fflush(g_result);
}
static uint64_t now_us(void) { return sceKernelGetProcessTimeWide(); }

#define CHK(call) \
	do \
	{ \
		int r_ = (call); \
		if(r_ < 0) \
		{ \
			say(RED, "Erreur %08X : %.50s", (unsigned)r_, #call); \
			logf_("ERROR %08X %s (line %d)", (unsigned)r_, #call, __LINE__); \
			return 0; \
		} \
	} while(0)

/* ---- captures ------------------------------------------------------------ */
static run_t* g_runs;
static int g_nruns;
static batch_t g_bt[128];
static int g_nbt;
static uint32_t* g_after[128]; /* VU memory after hand0338, per batch */
static double g_pairs;         /* VU pairs of all captured runs */

/* runs of caps-<tag>.bin appended to dst (at most max in all); -1: no file */
static int load_file(const char* tag, run_t* dst, int* n, int max)
{
	static cap_t tmp;
	char path[128];
	snprintf(path, sizeof(path), CAPS_DIR "caps-%s.bin", tag);
	FILE* f = fopen(path, "rb");
	if(!f) return say(RED, "Fichier introuvable : %s", path), -1;
	int got = 0;
	while(*n < max && fread(&tmp, sizeof(tmp), 1, f) == 1)
	{
		run_t* r = &dst[(*n)++];
		memcpy(r, &tmp, offsetof(cap_t, micro));
		memcpy(r->memIn, tmp.memIn, 16384);
		memcpy(r->memOut, tmp.memOut, 16384);
		got++;
	}
	fclose(f);
	logf_("# loaded caps-%s: %d runs", tag, got);
	return got;
}
static int load_caps(void)
{
	static const char* tags[] = {"0338", "0288", "0308"};
	g_runs = memalign(16, sizeof(run_t) * 128);
	if(!g_runs) return say(RED, "Pas assez de memoire"), 0;
	for(int t = 0; t < 3; t++)
		if(load_file(tags[t], g_runs, &g_nruns, 128) < 0) return 0;
	for(int r = 0; r < g_nruns; r++)
	{
		int32_t bl[8];
		int n = run_batches(&g_runs[r], bl);
		for(int i = 0; i < n && g_nbt < 128; i++) batch_info(&g_runs[r], r, bl[i], &g_bt[g_nbt++]);
		g_pairs += g_runs[r].cycles / 2;
	}
	return 1;
}

/* ---- CPU path: hand0338 on every captured run, checked like ../vu/check.c */
static int close_word(uint32_t a, uint32_t b)
{
	if(a == b) return 2;
	int32_t d = (int32_t)(a - b);
	if(d >= -2 && d <= 2) return 1;
	if(!((a >> 23) & 0xFF) || !((b >> 23) & 0xFF)) return 0;
	float fa, fb;
	memcpy(&fa, &a, 4);
	memcpy(&fb, &b, 4);
	if(isfinite(fa) && isfinite(fb) && fabsf(fa - fb) <= 1e-4f * fmaxf(fabsf(fa), fabsf(fb))) return 1;
	return 0;
}
static void init_state(vu_state* s, const run_t* c)
{
	memset(s, 0, sizeof(*s));
	memcpy(s->vf, c->in.vf, sizeof(c->in.vf));
	memcpy(&s->acc, c->in.acc, 16);
	for(int k = 0; k < 16; k++) s->vi[k] = (int16_t)c->in.vi[k];
	memcpy(&s->q, &c->in.q, 4);
	memcpy(&s->i, &c->in.i, 4);
	memcpy(&s->p, &c->in.p, 4);
	s->mac = c->in.mac;
	s->clip = c->in.clip;
	s->top = c->in.top;
	s->itop = c->in.itop;
}
static int run_hand(void)
{
	static vu_state s __attribute__((aligned(16)));
	static uint32_t mem[4096] __attribute__((aligned(16)));
	int ok = 0;
	for(int r = 0; r < g_nruns; r++)
	{
		init_state(&s, &g_runs[r]);
		memcpy(mem, g_runs[r].memIn, 16384);
		vu_hand0338(&s, mem, g_runs[r].addr);
		int good = 1;
		for(int w = 0; w < 4096; w++)
			if(!close_word(mem[w], g_runs[r].memOut[w])) good = 0;
		ok += good;
		for(int b = 0; b < g_nbt; b++)
			if(g_bt[b].run == r)
			{
				g_after[b] = memalign(16, 16384);
				if(!g_after[b]) return -1;
				memcpy(g_after[b], mem, 16384);
			}
	}
	return ok;
}

/* ---- the bench frame: COPIES x the captured batches ---------------------- */
#define NDRAW (COPIES * 128)
static int g_ndraw;
static int g_vbase[NDRAW], g_ibase[NDRAW], g_icount[NDRAW];
static int g_nvert, g_nidx;
static vtx_b* g_vb;   /* GPU memory */
static vtx_a* g_va;   /* GPU memory */
static uint16_t* g_idx; /* GPU memory */
static vtx_b* g_vbS;  /* the same three in cached memory (staging) */
static vtx_a* g_vaS;
static uint16_t* g_idxS;
static float* g_K;    /* constants per draw (G_N float4) */
static float g_KA[8] __attribute__((aligned(16)));

static void layout_frame(void)
{
	g_ndraw = COPIES * g_nbt;
	int v = 0, i = 0;
	for(int d = 0; d < g_ndraw; d++)
	{
		const batch_t* bt = &g_bt[d % g_nbt];
		g_vbase[d] = v, g_ibase[d] = i;
		v += bt->n, i += 3 * (bt->n - 2);
	}
	g_nvert = v, g_nidx = i;
}

/* GPU path, CPU side: constants, vertices, indices of every draw */
static void prep_frame(vtx_b* vb, uint16_t* idx)
{
	for(int d = 0; d < g_ndraw; d++)
	{
		const batch_t* bt = &g_bt[d % g_nbt];
		const run_t* c = &g_runs[bt->run];
		batch_consts(c, g_K + d * G_N * 4);
		prep_batch(c->memIn, bt, vb + g_vbase[d]);
		g_icount[d] = batch_indices(c->memIn, bt, (uint16_t)g_vbase[d], idx + g_ibase[d]);
	}
}
/* the same, one part at a time (part 0 constants, 1 vertices, 2 indices;
 * 3: vertices twice per draw, the second time with the VU memory hot) */
static void prep_part(int part, vtx_b* vb, uint16_t* idx)
{
	for(int d = 0; d < g_ndraw; d++)
	{
		const batch_t* bt = &g_bt[d % g_nbt];
		const run_t* c = &g_runs[bt->run];
		if(part == 0) batch_consts(c, g_K + d * G_N * 4);
		if(part == 1 || part == 3) prep_batch(c->memIn, bt, vb + g_vbase[d]);
		if(part == 3) prep_batch(c->memIn, bt, vb + g_vbase[d]);
		if(part == 2) g_icount[d] = batch_indices(c->memIn, bt, (uint16_t)g_vbase[d], idx + g_ibase[d]);
	}
}
/* CPU path, after the microprogram: its packet as vertices */
static void conv_frame(vtx_a* va)
{
	for(int d = 0; d < g_ndraw; d++) conv_batch(g_after[d % g_nbt], &g_bt[d % g_nbt], va + g_vbase[d]);
}
/* cached -> GPU memory by 64-byte NEON blocks (sizes rounded up: buffers
 * have room) */
static void copy_neon(void* dst, const void* src, size_t n)
{
	uint8_t* d = dst;
	const uint8_t* s = src;
	for(size_t i = 0; i < n; i += 64)
	{
		uint8x16_t a = vld1q_u8(s + i), b = vld1q_u8(s + i + 16), c = vld1q_u8(s + i + 32), e = vld1q_u8(s + i + 48);
		vst1q_u8(d + i, a);
		vst1q_u8(d + i + 16, b);
		vst1q_u8(d + i + 32, c);
		vst1q_u8(d + i + 48, e);
	}
}
static void copy_b(void)
{
	copy_neon(g_vb, g_vbS, sizeof(vtx_b) * g_nvert);
	copy_neon(g_idx, g_idxS, 2 * g_nidx);
}
static void copy_a(void) { copy_neon(g_va, g_vaS, sizeof(vtx_a) * g_nvert); }

/* ---- GXM ----------------------------------------------------------------- */
static SceGxmContext* g_ctx;
static SceGxmShaderPatcher* g_patcher;
static SceGxmVertexProgram *g_vpLight, *g_vpCopy;
enum { FP_FLAT, FP_TEX, NFP };
static SceGxmFragmentProgram *g_fpL[NFP], *g_fpC[NFP]; /* opaque, after vs_light / vs_copy */
static SceGxmFragmentProgram *g_fpTexBlend, *g_fpFlatAdd, *g_fpTexAdd; /* fills: alpha blend, additive */
static const SceGxmProgramParameter *g_parLight, *g_parCopy, *g_parBox;
static SceGxmVertexProgram* g_vpBox;
static SceGxmFragmentProgram* g_fpX[NFP]; /* after vs_box */
static SceGxmTexture g_texP8, g_texRGBA;
static SceGxmRenderTarget* g_rt[4];
static SceGxmColorSurface g_cs[4], g_csA, g_csB;
static SceGxmDepthStencilSurface g_ds;
static uint32_t *g_bufA, *g_bufB, *g_scratch;
static vtx_a* g_quad;
static uint16_t* g_quadIdx;
static const int RES[4][2] = {{480, 272}, {640, 368}, {720, 408}, {960, 544}};

#define ALIGN(x, a) (((x) + ((a) - 1)) & ~((a) - 1))
static void* gpu_alloc(SceKernelMemBlockType type, unsigned size, unsigned attribs)
{
	size = type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? ALIGN(size, 256 * 1024) : ALIGN(size, 4 * 1024);
	SceUID uid = sceKernelAllocMemBlock("gpu", type, size, NULL);
	void* mem = NULL;
	if(uid < 0 || sceKernelGetMemBlockBase(uid, &mem) < 0) return NULL;
	if(sceGxmMapMemory(mem, size, attribs) < 0) return NULL;
	return mem;
}
static void* usse_alloc(unsigned size, int fragment, unsigned* offset)
{
	size = ALIGN(size, 4096);
	SceUID uid = sceKernelAllocMemBlock("usse", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, size, NULL);
	void* mem = NULL;
	if(uid < 0 || sceKernelGetMemBlockBase(uid, &mem) < 0) return NULL;
	if((fragment ? sceGxmMapFragmentUsseMemory(mem, size, offset) : sceGxmMapVertexUsseMemory(mem, size, offset)) < 0) return NULL;
	return mem;
}
static void* host_alloc(void* u, unsigned size) { return (void)u, malloc(size); }
static void host_free(void* u, void* p) { (void)u, free(p); }
static void display_cb(const void* d) { (void)d; }

static int gxm_init(void)
{
	SceGxmInitializeParams ip;
	memset(&ip, 0, sizeof(ip));
	ip.displayQueueMaxPendingCount = 2;
	ip.displayQueueCallback = display_cb;
	ip.displayQueueCallbackDataSize = 4;
	ip.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
	CHK(sceGxmInitialize(&ip));
	unsigned fuOff;
	void* vdm = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ);
	void* vtx = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ);
	void* frg = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE, SCE_GXM_MEMORY_ATTRIB_READ);
	void* fu = usse_alloc(SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE, 1, &fuOff);
	if(!vdm || !vtx || !frg || !fu) return say(RED, "Memoire GPU (anneaux)"), 0;
	SceGxmContextParams cp;
	memset(&cp, 0, sizeof(cp));
	cp.hostMem = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
	cp.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
	cp.vdmRingBufferMem = vdm;
	cp.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
	cp.vertexRingBufferMem = vtx;
	cp.vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
	cp.fragmentRingBufferMem = frg;
	cp.fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
	cp.fragmentUsseRingBufferMem = fu;
	cp.fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
	cp.fragmentUsseRingBufferOffset = fuOff;
	CHK(sceGxmCreateContext(&cp, &g_ctx));

	/* surfaces: two 960x544 images for the check, one for the timings
	 * (smaller resolutions use its top-left corner), one depth buffer */
	const unsigned att = SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE;
	g_bufA = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 4 * SCREEN_W * SCREEN_H, att);
	g_bufB = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 4 * SCREEN_W * SCREEN_H, att);
	g_scratch = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 4 * SCREEN_W * SCREEN_H, att);
	void* depth = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * ALIGN(SCREEN_W, 32) * ALIGN(SCREEN_H, 32), att);
	if(!g_bufA || !g_bufB || !g_scratch || !depth) return say(RED, "Memoire GPU (images)"), 0;
	for(int r = 0; r < 4; r++)
	{
		SceGxmRenderTargetParams rp;
		memset(&rp, 0, sizeof(rp));
		rp.width = RES[r][0];
		rp.height = RES[r][1];
		rp.scenesPerFrame = 1;
		rp.multisampleMode = SCE_GXM_MULTISAMPLE_NONE;
		rp.driverMemBlock = -1;
		CHK(sceGxmCreateRenderTarget(&rp, &g_rt[r]));
		CHK(sceGxmColorSurfaceInit(&g_cs[r], SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
		                           SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, RES[r][0], RES[r][1], SCREEN_W, g_scratch));
	}
	CHK(sceGxmColorSurfaceInit(&g_csA, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
	                           SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SCREEN_W, SCREEN_H, SCREEN_W, g_bufA));
	CHK(sceGxmColorSurfaceInit(&g_csB, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
	                           SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SCREEN_W, SCREEN_H, SCREEN_W, g_bufB));
	CHK(sceGxmDepthStencilSurfaceInit(&g_ds, SCE_GXM_DEPTH_STENCIL_FORMAT_D16, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, ALIGN(SCREEN_W, 32), depth, NULL));
	sceGxmDepthStencilSurfaceSetBackgroundDepth(&g_ds, 0.0f); /* PS2: larger Z is nearer */

	const unsigned PB = 256 * 1024;
	unsigned vuOff, fuOff2;
	void* pbuf = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, PB, att);
	void* pvu = usse_alloc(PB, 0, &vuOff);
	void* pfu = usse_alloc(PB, 1, &fuOff2);
	if(!pbuf || !pvu || !pfu) return say(RED, "Memoire GPU (shaders)"), 0;
	SceGxmShaderPatcherParams pp;
	memset(&pp, 0, sizeof(pp));
	pp.hostAllocCallback = host_alloc;
	pp.hostFreeCallback = host_free;
	pp.bufferMem = pbuf;
	pp.bufferMemSize = PB;
	pp.vertexUsseMem = pvu;
	pp.vertexUsseMemSize = PB;
	pp.vertexUsseOffset = vuOff;
	pp.fragmentUsseMem = pfu;
	pp.fragmentUsseMemSize = PB;
	pp.fragmentUsseOffset = fuOff2;
	CHK(sceGxmShaderPatcherCreate(&pp, &g_patcher));
	return 1;
}

/* ---- shaders, compiled on the console ------------------------------------ */
static SceShaccCgSourceFile g_src;
static SceShaccCgSourceFile* open_cb(const char* fileName, const SceShaccCgSourceLocation* from, const SceShaccCgCompileOptions* o,
                                     const char** err)
{
	(void)fileName, (void)from, (void)o, (void)err;
	return &g_src;
}
static void* sh_malloc(unsigned int n) { return malloc(n); }

static SceGxmProgram* compile(const char* name, const char* text, int fragment)
{
	SceShaccCgCallbackList cb;
	sceShaccCgInitializeCallbackList(&cb, SCE_SHACCCG_TRIVIAL);
	cb.openFile = open_cb;
	g_src.fileName = "<built-in>";
	g_src.text = text;
	g_src.size = strlen(text);
	SceShaccCgCompileOptions o;
	sceShaccCgInitializeCompileOptions(&o);
	o.mainSourceFile = g_src.fileName;
	o.targetProfile = fragment ? SCE_SHACCCG_PROFILE_FP : SCE_SHACCCG_PROFILE_VP;
	o.entryFunctionName = "main";
	o.useFx = 1;
	o.locale = SCE_SHACCCG_ENGLISH;
	o.optimizationLevel = 3;
	logf_("# compiling %s", name);
	uint64_t t0 = now_us();
	const SceShaccCgCompileOutput* out = sceShaccCgCompileProgram(&o, &cb, 0);
	uint64_t t = now_us() - t0;
	if(!out)
	{
		say(RED, "Compilateur : pas de resultat pour %s", name);
		return NULL;
	}
	for(int i = 0; i < out->diagnosticCount; i++)
	{
		const SceShaccCgDiagnosticMessage* m = &out->diagnostics[i];
		logf_("# %s: %s line %d: %s", name, m->level == SCE_SHACCCG_DIAGNOSTIC_LEVEL_ERROR ? "error" : "warning",
		      m->location ? (int)m->location->lineNumber : -1, m->message);
		if(m->level == SCE_SHACCCG_DIAGNOSTIC_LEVEL_ERROR) say(RED, "%s l.%d : %.60s", name, m->location ? (int)m->location->lineNumber : -1, m->message);
	}
	SceGxmProgram* p = NULL;
	if(out->programData)
	{
		p = memalign(16, out->programSize);
		if(p) memcpy(p, out->programData, out->programSize);
		logf_("# shader %s: %u bytes, compiled in %.1f ms", name, out->programSize, t / 1000.0);
		say(GREY, "Shader %s compile (%u octets, %.0f ms)", name, out->programSize, t / 1000.0);
	}
	sceShaccCgDestroyCompileOutput(out);
	if(p && sceGxmProgramCheck(p) < 0)
	{
		say(RED, "Shader %s invalide", name);
		return NULL;
	}
	return p;
}

static int attr_s(const SceGxmProgram* g, const char* name, SceGxmVertexAttribute* a, int stream, unsigned off, SceGxmAttributeFormat fmt, int n)
{
	const SceGxmProgramParameter* p = sceGxmProgramFindParameterByName(g, name);
	if(!p)
	{
		say(RED, "Attribut %s absent", name);
		return 0;
	}
	a->streamIndex = (uint16_t)stream;
	a->offset = (uint16_t)off;
	a->format = (uint8_t)fmt;
	a->componentCount = (uint8_t)n;
	a->regIndex = (uint16_t)sceGxmProgramParameterGetResourceIndex(p);
	return 1;
}
static int attr(const SceGxmProgram* g, const char* name, SceGxmVertexAttribute* a, unsigned off, SceGxmAttributeFormat fmt, int n)
{
	return attr_s(g, name, a, 0, off, fmt, n);
}

static int shaders_init(void)
{
	logf_("# loading " SHACCCG);
	SceUID mod = sceKernelLoadStartModule(SHACCCG, 0, NULL, 0, NULL, NULL);
	if(mod < 0)
	{
		say(RED, "Compilateur de shaders introuvable (%08X) : " SHACCCG, (unsigned)mod);
		logf_("ERROR load " SHACCCG " %08X", (unsigned)mod);
		return 0;
	}
	sceShaccCgSetDefaultAllocator(sh_malloc, free);
	logf_("# shader compiler: %s", sceShaccCgGetVersionString() ? sceShaccCgGetVersionString() : "?");
	SceGxmProgram* vsL = compile("vs_light", VS_LIGHT_SRC, 0);
	SceGxmProgram* vsC = compile("vs_copy", VS_COPY_SRC, 0);
	SceGxmProgram* fsF = compile("fs_flat", FS_FLAT_SRC, 1);
	SceGxmProgram* fsT = compile("fs_tex", FS_TEX_SRC, 1);
	SceGxmProgram* vsB = compile("vs_box", VS_BOX_SRC, 0);
	if(!vsL || !vsC || !fsF || !fsT) return 0;
	if(!vsB) logf_("ERROR vs_box not compiled: no 0298 part"), say(RED, "Shader vs_box refuse : partie 0298 sautee");
	SceGxmShaderPatcherId idL, idC, idB, idF[NFP];
	CHK(sceGxmShaderPatcherRegisterProgram(g_patcher, vsL, &idL));
	CHK(sceGxmShaderPatcherRegisterProgram(g_patcher, vsC, &idC));
	if(vsB) CHK(sceGxmShaderPatcherRegisterProgram(g_patcher, vsB, &idB));
	CHK(sceGxmShaderPatcherRegisterProgram(g_patcher, fsF, &idF[FP_FLAT]));
	CHK(sceGxmShaderPatcherRegisterProgram(g_patcher, fsT, &idF[FP_TEX]));
	SceGxmVertexAttribute a[4];
	SceGxmVertexStream st;
	st.indexSource = SCE_GXM_INDEX_SOURCE_INDEX_16BIT;
	st.stride = sizeof(vtx_b);
	if(!attr(vsL, "aPos", &a[0], offsetof(vtx_b, pos), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3) ||
	   !attr(vsL, "aST", &a[1], offsetof(vtx_b, st), SCE_GXM_ATTRIBUTE_FORMAT_S16, 2) ||
	   !attr(vsL, "aNrm", &a[2], offsetof(vtx_b, nrm), SCE_GXM_ATTRIBUTE_FORMAT_U8, 3) ||
	   !attr(vsL, "aCol", &a[3], offsetof(vtx_b, col), SCE_GXM_ATTRIBUTE_FORMAT_U8, 3))
		return 0;
	CHK(sceGxmShaderPatcherCreateVertexProgram(g_patcher, idL, a, 4, &st, 1, &g_vpLight));
	st.stride = sizeof(vtx_a);
	if(!attr(vsC, "aXYZ", &a[0], offsetof(vtx_a, xyz), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3) ||
	   !attr(vsC, "aSTQ", &a[1], offsetof(vtx_a, stq), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3) ||
	   !attr(vsC, "aCol", &a[2], offsetof(vtx_a, rgba), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4))
		return 0;
	CHK(sceGxmShaderPatcherCreateVertexProgram(g_patcher, idC, a, 3, &st, 1, &g_vpCopy));
	/* vs_box: stream 0 the 12-vertex template, stream 1 one box per
	 * instance, read from VU memory (4 qwords: px, pz as floats, the other
	 * fields 32-bit integers below 65536: their low halves) */
	if(vsB)
	{
		SceGxmVertexAttribute b[11];
		SceGxmVertexStream bs[2] = {{sizeof(vtx_t), SCE_GXM_INDEX_SOURCE_INDEX_16BIT}, {64, SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT}};
		static const char* u16[8] = {"aPY", "aH", "aSin", "aCos", "aW", "aD", "aSo0", "aSo1"};
		static const unsigned u16off[8] = {16, 20, 24, 28, 48, 52, 56, 60};
		if(!attr_s(vsB, "aSel", &b[0], 0, offsetof(vtx_t, sel), SCE_GXM_ATTRIBUTE_FORMAT_S8, 4) ||
		   !attr_s(vsB, "aSt", &b[1], 0, offsetof(vtx_t, st), SCE_GXM_ATTRIBUTE_FORMAT_S8, 4) ||
		   !attr_s(vsB, "aPXZ", &b[2], 1, 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 2))
			return 0;
		for(int k = 0; k < 8; k++)
			if(!attr_s(vsB, u16[k], &b[3 + k], 1, u16off[k], SCE_GXM_ATTRIBUTE_FORMAT_U16, 1)) return 0;
		CHK(sceGxmShaderPatcherCreateVertexProgram(g_patcher, idB, b, 11, bs, 2, &g_vpBox));
	}
	static const SceGxmBlendInfo blend = {SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
	                                      SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
	                                      SCE_GXM_BLEND_FACTOR_SRC_ALPHA, SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA};
	static const SceGxmBlendInfo add = {SCE_GXM_COLOR_MASK_ALL, SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FUNC_ADD,
	                                    SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ONE};
	for(int f = 0; f < NFP; f++)
	{
		CHK(sceGxmShaderPatcherCreateFragmentProgram(g_patcher, idF[f], SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, NULL, vsL, &g_fpL[f]));
		CHK(sceGxmShaderPatcherCreateFragmentProgram(g_patcher, idF[f], SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, NULL, vsC, &g_fpC[f]));
		if(vsB) CHK(sceGxmShaderPatcherCreateFragmentProgram(g_patcher, idF[f], SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, NULL, vsB, &g_fpX[f]));
	}
	CHK(sceGxmShaderPatcherCreateFragmentProgram(g_patcher, idF[FP_TEX], SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, &add, vsC, &g_fpTexAdd));
	CHK(sceGxmShaderPatcherCreateFragmentProgram(g_patcher, idF[FP_TEX], SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, &blend, vsC, &g_fpTexBlend));
	CHK(sceGxmShaderPatcherCreateFragmentProgram(g_patcher, idF[FP_FLAT], SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, &add, vsC, &g_fpFlatAdd));
	g_parLight = sceGxmProgramFindParameterByName(vsL, "K");
	g_parCopy = sceGxmProgramFindParameterByName(vsC, "K");
	g_parBox = vsB ? sceGxmProgramFindParameterByName(vsB, "K") : NULL;
	if(!g_parLight || !g_parCopy || (vsB && !g_parBox)) return say(RED, "Uniforme K absente"), 0;
	return 1;
}

/* ---- textures: a 256x256 facade (bricks, windows), 8-bit palette and the
 * same in 32 bits; alpha 0x80 (1.0 for the GS), in CDRAM ------------------ */
static int textures_init(void)
{
	const unsigned att = SCE_GXM_MEMORY_ATTRIB_READ;
	uint8_t* p8 = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 256 * 256 + 1024, att);
	uint32_t* rgba = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 4 * 256 * 256, att);
	if(!p8 || !rgba) return say(RED, "Memoire GPU (textures)"), 0;
	uint32_t* pal = (uint32_t*)(p8 + 256 * 256); /* 64-byte aligned */
	facade_fill(p8, pal, rgba);
	CHK(sceGxmTextureInitLinear(&g_texP8, p8, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, 256, 256, 0));
	CHK(sceGxmTextureSetPalette(&g_texP8, pal));
	CHK(sceGxmTextureInitLinear(&g_texRGBA, rgba, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 256, 256, 0));
	/* not fatal: a refused setting stays at its default (point, repeat) */
	SceGxmTexture* t[2] = {&g_texP8, &g_texRGBA};
	for(int k = 0; k < 2; k++)
	{
		int e[4] = {sceGxmTextureSetMinFilter(t[k], SCE_GXM_TEXTURE_FILTER_LINEAR), sceGxmTextureSetMagFilter(t[k], SCE_GXM_TEXTURE_FILTER_LINEAR),
		            sceGxmTextureSetUAddrMode(t[k], SCE_GXM_TEXTURE_ADDR_REPEAT), sceGxmTextureSetVAddrMode(t[k], SCE_GXM_TEXTURE_ADDR_REPEAT)};
		logf_("# texture %s: min/mag filter linear %08X %08X, repeat %08X %08X", k ? "32-bit" : "8-bit palette", (unsigned)e[0], (unsigned)e[1],
		      (unsigned)e[2], (unsigned)e[3]);
	}
	return 1;
}

/* ---- drawing ------------------------------------------------------------- */
static int g_first, g_last; /* draws of the current frame */
static int g_depthTest = 1;
static int g_fp = FP_TEX; /* pixels of the batches */

static void set_fp(SceGxmFragmentProgram* fp, int tex)
{
	sceGxmSetFragmentProgram(g_ctx, fp);
	if(tex) sceGxmSetFragmentTexture(g_ctx, 0, &g_texP8);
}
static void draw_light(void)
{
	sceGxmSetVertexProgram(g_ctx, g_vpLight);
	set_fp(g_fpL[g_fp], g_fp == FP_TEX);
	sceGxmSetVertexStream(g_ctx, 0, g_vb);
	for(int d = g_first; d < g_last; d++)
	{
		if(!g_icount[d]) continue;
		void* ub;
		sceGxmReserveVertexDefaultUniformBuffer(g_ctx, &ub);
		sceGxmSetUniformDataF(ub, g_parLight, 0, G_N * 4, g_K + d * G_N * 4);
		sceGxmDraw(g_ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, g_idx + g_ibase[d], g_icount[d]);
	}
}
static void draw_copy(void)
{
	sceGxmSetVertexProgram(g_ctx, g_vpCopy);
	set_fp(g_fpC[g_fp], g_fp == FP_TEX);
	sceGxmSetVertexStream(g_ctx, 0, g_va);
	for(int d = g_first; d < g_last; d++)
	{
		if(!g_icount[d]) continue;
		void* ub;
		sceGxmReserveVertexDefaultUniformBuffer(g_ctx, &ub);
		sceGxmSetUniformDataF(ub, g_parCopy, 0, 8, g_KA);
		sceGxmDraw(g_ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, g_idx + g_ibase[d], g_icount[d]);
	}
}
/* full-screen layers: g_layers quads with g_fillFp and g_fillTex (NULL: no
 * texture); g_zstep: each layer nearer than the one before */
static int g_layers, g_zstep;
static SceGxmFragmentProgram* g_fillFp;
static const SceGxmTexture* g_fillTex;
static void draw_fill(void)
{
	sceGxmSetVertexProgram(g_ctx, g_vpCopy);
	sceGxmSetFragmentProgram(g_ctx, g_fillFp);
	if(g_fillTex) sceGxmSetFragmentTexture(g_ctx, 0, g_fillTex);
	sceGxmSetVertexStream(g_ctx, 0, g_quad);
	for(int l = 0; l < g_layers; l++)
	{
		float K[8];
		memcpy(K, g_KA, sizeof(K));
		if(g_zstep) K[4] *= (float)(1 + l);
		void* ub;
		sceGxmReserveVertexDefaultUniformBuffer(g_ctx, &ub);
		sceGxmSetUniformDataF(ub, g_parCopy, 0, 8, K);
		sceGxmDraw(g_ctx, SCE_GXM_PRIMITIVE_TRIANGLE_STRIP, SCE_GXM_INDEX_FORMAT_U16, g_quadIdx, 4);
	}
}

typedef void (*draw_fn)(void);
static void scene(const SceGxmRenderTarget* rt, const SceGxmColorSurface* cs, int w, int h, int vonly, draw_fn fn)
{
	sceGxmBeginScene(g_ctx, 0, rt, NULL, NULL, NULL, cs, &g_ds);
	sceGxmSetViewportEnable(g_ctx, SCE_GXM_VIEWPORT_ENABLED);
	sceGxmSetViewport(g_ctx, w * 0.5f, w * 0.5f, h * 0.5f, -h * 0.5f, 0.0f, 1.0f);
	sceGxmSetRegionClip(g_ctx, vonly ? SCE_GXM_REGION_CLIP_ALL : SCE_GXM_REGION_CLIP_NONE, 0, 0, w - 1, h - 1);
	sceGxmSetCullMode(g_ctx, SCE_GXM_CULL_NONE);
	sceGxmSetFrontDepthFunc(g_ctx, g_depthTest ? SCE_GXM_DEPTH_FUNC_GREATER_EQUAL : SCE_GXM_DEPTH_FUNC_ALWAYS);
	sceGxmSetFrontDepthWriteEnable(g_ctx, g_depthTest ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
	if(fn) fn();
	sceGxmEndScene(g_ctx, NULL, NULL);
}

/* microseconds per frame: CPU to submit it (begin to end of scene), one
 * frame at a time (submit + GPU), NF frames in a row (CPU and GPU overlap) */
struct gt
{
	double submit, serial, piped;
};
static struct gt measure(int r, int vonly, draw_fn fn)
{
	const int w = RES[r][0], h = RES[r][1];
	for(int i = 0; i < 3; i++)
	{
		scene(g_rt[r], &g_cs[r], w, h, vonly, fn);
		sceGxmFinish(g_ctx);
	}
	double sub = 0, ser = 0;
	for(int i = 0; i < NF; i++)
	{
		uint64_t t0 = now_us();
		scene(g_rt[r], &g_cs[r], w, h, vonly, fn);
		uint64_t t1 = now_us();
		sceGxmFinish(g_ctx);
		uint64_t t2 = now_us();
		sub += (double)(t1 - t0), ser += (double)(t2 - t0);
	}
	uint64_t t0 = now_us();
	for(int i = 0; i < NF; i++) scene(g_rt[r], &g_cs[r], w, h, vonly, fn);
	sceGxmFinish(g_ctx);
	uint64_t t1 = now_us();
	struct gt g = {sub / NF, ser / NF, (double)(t1 - t0) / NF};
	return g;
}

/* ---- check: both paths at 960x544, pixels compared ----------------------- */
static void clear_buf(uint32_t* b)
{
	for(int i = 0; i < SCREEN_W * SCREEN_H; i++) b[i] = 0xFF202020;
}
/* fp: FP_FLAT (strict: the Mac replay, rastcheck.cpp, has 4 pixels off by
 * more than 8 levels, 0.02 %) or FP_TEX (for the eye; texture filtering of
 * slightly different S/Q, T/Q may add a few) */
static int check_images(const char* tag, int fp, draw_fn cpu, draw_fn gpu, int ndraw)
{
	const char* name = fp == FP_FLAT ? "flat" : "tex";
	g_fp = fp;
	g_first = 0, g_last = ndraw;
	clear_buf(g_bufA);
	clear_buf(g_bufB);
	scene(g_rt[3], &g_csA, SCREEN_W, SCREEN_H, 0, cpu);
	sceGxmFinish(g_ctx);
	scene(g_rt[3], &g_csB, SCREEN_W, SCREEN_H, 0, gpu);
	sceGxmFinish(g_ctx);
	long cov_a = 0, cov_b = 0, hist[5] = {0};
	double sum = 0;
	int maxd = 0;
	for(int i = 0; i < SCREEN_W * SCREEN_H; i++)
	{
		uint32_t a = g_bufA[i], b = g_bufB[i];
		cov_a += a != 0xFF202020, cov_b += b != 0xFF202020;
		int d = 0;
		for(int s = 0; s < 24; s += 8)
		{
			int e = abs((int)((a >> s) & 0xFF) - (int)((b >> s) & 0xFF));
			if(e > d) d = e;
		}
		if(!(a == 0xFF202020 && b == 0xFF202020)) sum += d;
		if(d > maxd) maxd = d;
		hist[d == 0 ? 0 : d <= 2 ? 1 : d <= 8 ? 2 : d <= 32 ? 3 : 4]++;
	}
	long cov = cov_a > cov_b ? cov_a : cov_b;
	double pct_far = cov ? 100.0 * (hist[3] + hist[4]) / cov : 0;
	logf_("check %s %s 960x544: covered pixels cpu %ld gpu %ld; max channel difference: 0 %ld, 1-2 %ld, 3-8 %ld, 9-32 %ld, >32 %ld; mean %.3f over covered; max %d; off by more than 8: %.2f %%",
	      tag, name, cov_a, cov_b, hist[0], hist[1], hist[2], hist[3], hist[4], cov ? sum / cov : 0, maxd, pct_far);
	int ok = cov_a > 1000 && pct_far < (fp == FP_FLAT ? 0.5 : 2.0);
	say(ok ? GREEN : RED, "%s, images CPU/GPU (%s) : %ld/%ld pixels, %.2f %% differents", tag, fp == FP_FLAT ? "couleurs" : "texture", cov_a,
	    cov_b, pct_far);
	return ok;
}


/* ---- VU1 program 0x0298 (upright boxes) ---------------------------------- */
#define NR298 40
#define MAXBOX 1024
static run_t* g_r298;
static int g_n298;                                /* runs */
static int g_bfirst[NR298], g_bcount[NR298];       /* box list of each run (qword, count) */
static double g_pairs298;
static uint32_t* g_vum298;                         /* the runs' VU memory, GPU-visible (4096 words each) */
static uint32_t* g_pk298;                          /* CPU path: each drawn box's packet (37 qwords), as kicked */
static int g_npk, g_pkfirst[NR298], g_pkcount[NR298];
static vtx_t* g_tmpl;                              /* GPU memory: template, indices */
static uint16_t* g_boxIdx;
#define ND298 (COPIES298 * NR298)
static float* g_K298;                              /* constants per draw */
static vtx_a* g_va298;                             /* CPU path vertices, indices (GPU memory) */
static uint16_t* g_idx298;
static int g_vbase298[ND298], g_ibase298[ND298], g_icount298[ND298], g_nd298, g_nv298, g_ni298;

void on_kick(void* s, uint32_t* mem, int32_t pk)
{
	(void)s;
	if(!g_pk298 || g_npk >= MAXBOX) return;
	uint32_t* o = g_pk298 + g_npk++ * 148;
	for(int k = 0; k < 37; k++) memcpy(o + 4 * k, mem + ((pk + k) & 0x3FF) * 4, 16);
}

/* hand0298 on every run (checked like ../vu/check.c), its packets kept */
static int run298(void)
{
	static uint32_t mem[4096] __attribute__((aligned(16)));
	int ok = 0;
	g_pk298 = memalign(16, MAXBOX * 148 * 4);
	if(!g_pk298) return -1;
	for(int r = 0; r < g_n298; r++)
	{
		const run_t* c = &g_r298[r];
		memcpy(mem, c->memIn, 16384);
		g_pkfirst[r] = g_npk;
		run_hand0298(c->in.vf, c->in.vi, mem, c->addr);
		g_pkcount[r] = g_npk - g_pkfirst[r];
		int good = 1;
		for(int w = 0; w < 4096; w++)
			if(!close_word(mem[w], c->memOut[w])) good = 0;
		ok += good;
		g_bcount[r] = box_list(c, &g_bfirst[r]);
		if(g_bfirst[r] + 4 * g_bcount[r] > 1024) /* would wrap around VU memory: not for the GPU */
			logf_("# run %d: box list wraps around VU memory, %d boxes dropped", r, g_bcount[r]), g_bcount[r] = 0;
		g_pairs298 += c->cycles / 2;
	}
	return ok;
}

static void layout298(void)
{
	g_nd298 = COPIES298 * g_n298;
	int v = 0, i = 0;
	for(int d = 0; d < g_nd298; d++)
	{
		int r = d % g_n298;
		g_vbase298[d] = v, g_ibase298[d] = i;
		v += 12 * g_pkcount[r], i += 18 * g_pkcount[r];
	}
	g_nv298 = v, g_ni298 = i;
}
/* GPU path, CPU side: the constants of every draw (the boxes stay where
 * they are) */
static void prep298(void)
{
	for(int d = 0; d < g_nd298; d++) box_consts(&g_r298[d % g_n298], g_K298 + d * B_N * 4);
}
/* CPU path, after the microprogram: its packets as vertices and triangles */
static void conv298(void)
{
	for(int d = 0; d < g_nd298; d++)
	{
		int r = d % g_n298, m = 0;
		for(int b = 0; b < g_pkcount[r]; b++)
			m += box_packet(g_pk298 + (g_pkfirst[r] + b) * 148, 0, (uint16_t)(g_vbase298[d] + 12 * b), g_va298 + g_vbase298[d] + 12 * b,
			                g_idx298 + g_ibase298[d] + m);
		g_icount298[d] = m;
	}
}
static void draw_box(void)
{
	sceGxmSetVertexProgram(g_ctx, g_vpBox);
	set_fp(g_fpX[g_fp], g_fp == FP_TEX);
	sceGxmSetVertexStream(g_ctx, 0, g_tmpl);
	for(int d = g_first; d < g_last; d++)
	{
		int r = d % g_n298;
		if(!g_bcount[r]) continue;
		sceGxmSetVertexStream(g_ctx, 1, g_vum298 + r * 4096 + g_bfirst[r] * 4);
		void* ub;
		sceGxmReserveVertexDefaultUniformBuffer(g_ctx, &ub);
		sceGxmSetUniformDataF(ub, g_parBox, 0, B_N * 4, g_K298 + d * B_N * 4);
		sceGxmDrawInstanced(g_ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, g_boxIdx, 18 * g_bcount[r], 18);
	}
}
static void draw_copy298(void)
{
	sceGxmSetVertexProgram(g_ctx, g_vpCopy);
	set_fp(g_fpC[g_fp], g_fp == FP_TEX);
	sceGxmSetVertexStream(g_ctx, 0, g_va298);
	for(int d = g_first; d < g_last; d++)
	{
		if(!g_icount298[d]) continue;
		void* ub;
		sceGxmReserveVertexDefaultUniformBuffer(g_ctx, &ub);
		sceGxmSetUniformDataF(ub, g_parCopy, 0, 8, g_KA);
		sceGxmDraw(g_ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, g_idx298 + g_ibase298[d], g_icount298[d]);
	}
}
static int init298(void)
{
	g_vum298 = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, g_n298 * 16384, SCE_GXM_MEMORY_ATTRIB_READ);
	g_tmpl = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4096, SCE_GXM_MEMORY_ATTRIB_READ);
	g_va298 = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, sizeof(vtx_a) * g_nv298 + 64, SCE_GXM_MEMORY_ATTRIB_READ);
	g_idx298 = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * g_ni298 + 64, SCE_GXM_MEMORY_ATTRIB_READ);
	g_K298 = memalign(16, sizeof(float) * B_N * 4 * g_nd298);
	if(!g_vum298 || !g_tmpl || !g_va298 || !g_idx298 || !g_K298) return say(RED, "Memoire GPU (0298)"), 0;
	for(int r = 0; r < g_n298; r++) memcpy(g_vum298 + r * 4096, g_r298[r].memIn, 16384);
	memcpy(g_tmpl, BOX_TEMPLATE, sizeof(BOX_TEMPLATE));
	g_boxIdx = (uint16_t*)((uint8_t*)g_tmpl + 1024);
	memcpy(g_boxIdx, BOX_INDICES, sizeof(BOX_INDICES));
	return 1;
}

/* ---- a city frame's GS work, synthetic (ville, vue sur la rue, NOTES.md
 * steps 2-3): 26 x (256x256 target, display) = 52 render target changes,
 * 910 draws; display 3.3 M pixels at the PS2's 640x448 (31 % opaque
 * textured with depth, 69 % blended textured, 3 of them full-screen
 * additive blends of the 256x256 target), the 256x256 target 5 M pixels of
 * flat additive 40x40 quads. The display scales with the Vita resolution,
 * the 256x256 target does not. ------------------------------------------- */
enum { FK_OPAQUE, FK_BLEND, FK_ADD, FK_BLIT };
typedef struct
{
	uint8_t seg, target, kind; /* target 0: display, 1: 256x256 */
	uint16_t n;                /* quads */
	uint32_t first;            /* first index */
} fdraw_t;
#define NSEG 26
#define MAXFQ 12000
static fdraw_t g_fd[NSEG * 40];
static int g_nfd;
static vtx_a* g_fv;
static uint16_t* g_fi;
static float g_Kdisp[8] __attribute__((aligned(16))), g_K256[8] __attribute__((aligned(16)));
static SceGxmRenderTarget *g_rt256, *g_rtCity[4]; /* city frame: several scenes per frame */
static int g_cityScenes;
static SceGxmColorSurface g_cs256;
static SceGxmDepthStencilSurface g_ds256, g_dsS, g_dsLS; /* 256x256; display depth stored, loaded and stored */
static SceGxmTexture g_tex256;
static int g_fnq;
static double g_fpix[2]; /* pixels drawn at the PS2's size: display, 256x256 */

static void fquad(float x, float y, float w, float h, float z, const uint8_t* rgba, float s0, float t0, float s1, float t1)
{
	vtx_a* v = g_fv + 4 * g_fnq;
	uint16_t* ix = g_fi + 6 * g_fnq;
	for(int k = 0; k < 4; k++)
	{
		v[k].xyz[0] = x + ((k & 1) ? w : 0), v[k].xyz[1] = y + ((k & 2) ? h : 0), v[k].xyz[2] = z;
		v[k].stq[0] = (k & 1) ? s1 : s0, v[k].stq[1] = (k & 2) ? t1 : t0, v[k].stq[2] = 1.0f;
		memcpy(v[k].rgba, rgba, 4);
	}
	static const uint16_t q[6] = {0, 1, 2, 1, 2, 3};
	for(int k = 0; k < 6; k++) ix[k] = (uint16_t)(4 * g_fnq + q[k]);
	g_fnq++;
}
static void fdraw(int seg, int target, int kind, int nq, uint32_t* seed)
{
	fdraw_t* f = &g_fd[g_nfd++];
	f->seg = (uint8_t)seg, f->target = (uint8_t)target, f->kind = (uint8_t)kind, f->n = (uint16_t)nq, f->first = 6u * g_fnq;
	for(int i = 0; i < nq; i++)
	{
		uint32_t h1 = hash32((*seed)++), h2 = hash32((*seed)++);
		uint8_t c[4];
		if(kind == FK_BLIT)
		{
			c[0] = c[1] = c[2] = 128, c[3] = 128;
			fquad(0, 0, 640, 448, 0, c, 0, 0, 1, 1);
			g_fpix[0] += 640.0 * 448;
		}
		else if(kind == FK_ADD)
		{
			c[0] = (uint8_t)(8 + (h2 & 31)), c[1] = (uint8_t)(8 + ((h2 >> 5) & 31)), c[2] = (uint8_t)(8 + ((h2 >> 10) & 31)), c[3] = 128;
			fquad((float)(h1 % 217), (float)((h1 >> 16) % 217), 40, 40, 0, c, 0, 0, 0, 0);
			g_fpix[1] += 1600;
		}
		else
		{
			c[0] = c[1] = c[2] = 128, c[3] = kind == FK_OPAQUE ? 128 : (uint8_t)(64 + (h2 & 63));
			float x = (float)(h1 % 623), y = (float)((h1 >> 16) % 431), z = (float)(1000 + (h2 >> 8) % 59000);
			float s = (float)((h2 >> 4) & 255) / 256.0f, t = (float)((h2 >> 12) & 255) / 256.0f;
			fquad(x, y, 17, 17, z, c, s, t, s + 17.0f / 256, t + 17.0f / 256);
			g_fpix[0] += 289;
		}
	}
}
static int frame_init(void)
{
	const unsigned att = SCE_GXM_MEMORY_ATTRIB_READ | SCE_GXM_MEMORY_ATTRIB_WRITE;
	g_fv = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, MAXFQ * 4 * sizeof(vtx_a), SCE_GXM_MEMORY_ATTRIB_READ);
	g_fi = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, MAXFQ * 6 * 2, SCE_GXM_MEMORY_ATTRIB_READ);
	void* c256 = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 4 * 256 * 256, att);
	void* d256 = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * 256 * 256, att);
	if(!g_fv || !g_fi || !c256 || !d256) return say(RED, "Memoire GPU (image de ville)"), 0;
	memset(c256, 0, 4 * 256 * 256);
	SceGxmRenderTargetParams rp;
	memset(&rp, 0, sizeof(rp));
	rp.multisampleMode = SCE_GXM_MULTISAMPLE_NONE, rp.driverMemBlock = -1;
	/* as many scenes per frame as the driver takes (8 at most, it seems) */
	for(g_cityScenes = 8; g_cityScenes > 1; g_cityScenes /= 2)
	{
		rp.width = 256, rp.height = 256, rp.scenesPerFrame = (uint16_t)g_cityScenes;
		if(sceGxmCreateRenderTarget(&rp, &g_rt256) >= 0) break;
	}
	if(g_cityScenes == 1)
	{
		rp.scenesPerFrame = 1;
		CHK(sceGxmCreateRenderTarget(&rp, &g_rt256));
	}
	for(int r = 0; r < 4; r++)
	{
		rp.width = RES[r][0], rp.height = RES[r][1], rp.scenesPerFrame = (uint16_t)g_cityScenes;
		CHK(sceGxmCreateRenderTarget(&rp, &g_rtCity[r]));
	}
	logf_("# city frame render targets: %d scenes per frame", g_cityScenes);
	CHK(sceGxmColorSurfaceInit(&g_cs256, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
	                           SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, 256, 256, 256, c256));
	CHK(sceGxmDepthStencilSurfaceInit(&g_ds256, SCE_GXM_DEPTH_STENCIL_FORMAT_D16, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, 256, d256, NULL));
	CHK(sceGxmTextureInitLinear(&g_tex256, c256, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, 256, 256, 0));
	sceGxmTextureSetMinFilter(&g_tex256, SCE_GXM_TEXTURE_FILTER_LINEAR);
	sceGxmTextureSetMagFilter(&g_tex256, SCE_GXM_TEXTURE_FILTER_LINEAR);
	g_dsS = g_dsLS = g_ds;
	sceGxmDepthStencilSurfaceSetForceStoreMode(&g_dsS, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
	sceGxmDepthStencilSurfaceSetForceStoreMode(&g_dsLS, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
	sceGxmDepthStencilSurfaceSetForceLoadMode(&g_dsLS, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
	const float kd[8] = {2.0f / 640, -1.0f, -2.0f / 448, 1.0f, PS2_ZS, 0, 0, 0}, k2[8] = {2.0f / 256, -1.0f, -2.0f / 256, 1.0f, PS2_ZS, 0, 0, 0};
	memcpy(g_Kdisp, kd, sizeof(kd));
	memcpy(g_K256, k2, sizeof(k2));
	uint32_t seed = 12345;
	for(int seg = 0; seg < NSEG; seg++)
	{
		for(int d = 0; d < 5; d++) fdraw(seg, 1, FK_ADD, 24, &seed);
		for(int d = 0; d < 9; d++) fdraw(seg, 0, FK_OPAQUE, 15, &seed);
		for(int d = 0; d < 21; d++)
			if(d == 0 && seg % 8 == 0 && seg > 0)
				fdraw(seg, 0, FK_BLIT, 1, &seed);
			else
				fdraw(seg, 0, FK_BLEND, 9, &seed);
	}
	logf_("# city frame: %d draws, %d quads, display %.2f M pixels at 640x448, 256x256 target %.2f M pixels", g_nfd, g_fnq, g_fpix[0] / 1e6,
	      g_fpix[1] / 1e6);
	return 1;
}

static int g_fseg0, g_fseg1, g_ftarget;
static void draw_frame_part(void)
{
	sceGxmSetVertexProgram(g_ctx, g_vpCopy);
	sceGxmSetVertexStream(g_ctx, 0, g_fv);
	int kind = -1;
	for(int i = 0; i < g_nfd; i++)
	{
		const fdraw_t* f = &g_fd[i];
		if(f->target != g_ftarget || f->seg < g_fseg0 || f->seg >= g_fseg1) continue;
		if(f->kind != kind)
		{
			kind = f->kind;
			switch(kind)
			{
			case FK_OPAQUE:
				set_fp(g_fpC[FP_TEX], 1);
				sceGxmSetFrontDepthFunc(g_ctx, SCE_GXM_DEPTH_FUNC_GREATER_EQUAL);
				sceGxmSetFrontDepthWriteEnable(g_ctx, SCE_GXM_DEPTH_WRITE_ENABLED);
				break;
			case FK_BLEND:
				set_fp(g_fpTexBlend, 1);
				sceGxmSetFrontDepthFunc(g_ctx, SCE_GXM_DEPTH_FUNC_GREATER_EQUAL);
				sceGxmSetFrontDepthWriteEnable(g_ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
				break;
			case FK_ADD:
				sceGxmSetFragmentProgram(g_ctx, g_fpFlatAdd);
				sceGxmSetFrontDepthFunc(g_ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
				sceGxmSetFrontDepthWriteEnable(g_ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
				break;
			default:
				sceGxmSetFragmentProgram(g_ctx, g_fpTexAdd);
				sceGxmSetFragmentTexture(g_ctx, 0, &g_tex256);
				sceGxmSetFrontDepthFunc(g_ctx, SCE_GXM_DEPTH_FUNC_ALWAYS);
				sceGxmSetFrontDepthWriteEnable(g_ctx, SCE_GXM_DEPTH_WRITE_DISABLED);
				break;
			}
		}
		void* ub;
		sceGxmReserveVertexDefaultUniformBuffer(g_ctx, &ub);
		sceGxmSetUniformDataF(ub, g_parCopy, 0, 8, f->target ? g_K256 : g_Kdisp);
		sceGxmDraw(g_ctx, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, g_fi + f->first, 6u * f->n);
	}
}
static void fscene(int r, int target, const SceGxmDepthStencilSurface* ds, int seg0, int seg1, int draw)
{
	const int w = target ? 256 : RES[r][0], h = target ? 256 : RES[r][1];
	sceGxmBeginScene(g_ctx, 0, target ? g_rt256 : g_rtCity[r], NULL, NULL, NULL, target ? &g_cs256 : &g_cs[r], ds);
	sceGxmSetViewportEnable(g_ctx, SCE_GXM_VIEWPORT_ENABLED);
	sceGxmSetViewport(g_ctx, w * 0.5f, w * 0.5f, h * 0.5f, -h * 0.5f, 0.0f, 1.0f);
	sceGxmSetRegionClip(g_ctx, SCE_GXM_REGION_CLIP_NONE, 0, 0, w - 1, h - 1);
	sceGxmSetCullMode(g_ctx, SCE_GXM_CULL_NONE);
	if(draw) g_ftarget = target, g_fseg0 = seg0, g_fseg1 = seg1, draw_frame_part();
	sceGxmEndScene(g_ctx, NULL, NULL);
}
enum { FM_52, FM_2, FM_SWITCH };
static int g_fmode;
static void city_frame(int r)
{
	if(g_fmode == FM_2)
	{
		fscene(r, 1, &g_ds256, 0, NSEG, 1);
		fscene(r, 0, &g_ds, 0, NSEG, 1);
		return;
	}
	for(int seg = 0; seg < NSEG; seg++)
	{
		fscene(r, 1, &g_ds256, seg, seg + 1, g_fmode == FM_52);
		fscene(r, 0, seg ? &g_dsLS : &g_dsS, seg, seg + 1, g_fmode == FM_52);
	}
}
static struct gt measure_frame(int r)
{
	for(int i = 0; i < 3; i++) city_frame(r), sceGxmFinish(g_ctx);
	double sub = 0, ser = 0;
	for(int i = 0; i < NF; i++)
	{
		uint64_t t0 = now_us();
		city_frame(r);
		uint64_t t1 = now_us();
		sceGxmFinish(g_ctx);
		uint64_t t2 = now_us();
		sub += (double)(t1 - t0), ser += (double)(t2 - t0);
	}
	uint64_t t0 = now_us();
	for(int i = 0; i < NF; i++) city_frame(r);
	sceGxmFinish(g_ctx);
	uint64_t t1 = now_us();
	struct gt g = {sub / NF, ser / NF, (double)(t1 - t0) / NF};
	return g;
}

/* ---- the bench ----------------------------------------------------------- */
static int bench(void)
{
	sceIoMkdir(OUT_DIR, 0777);
	g_result = fopen(OUT_DIR "result.txt", "w");
	if(!g_result) say(RED, "Impossible d'ecrire " OUT_DIR "result.txt");
	logf_("# SM2 GPU bench, CPU %d MHz, bus %d MHz, GPU %d MHz, GPU crossbar %d MHz", g_mhz, scePowerGetBusClockFrequency(),
	      scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency());
	say(GREY, "Chargement des captures (" CAPS_DIR ")...");
	if(!load_caps()) return 0;
	__asm__ volatile("vmsr fpscr, %0" ::"r"(1u << 24)); /* flush to zero, like the VU1 bench */
	int ok = run_hand();
	if(ok < 0) return say(RED, "Pas assez de memoire"), 0;
	layout_frame();
	long ntri = 0;
	logf_("# %d runs, %d batches, %.0f VU pairs; hand0338 on the CPU: %d/%d runs give Play!'s results", g_nruns, g_nbt, g_pairs, ok, g_nruns);
	say(ok == g_nruns ? GREEN : RED, "%d executions, %d lots ; programme 0338 sur CPU : %d/%d justes", g_nruns, g_nbt, ok, g_nruns);
	g_r298 = memalign(16, sizeof(run_t) * NR298);
	if(!g_r298 || load_file("0298", g_r298, &g_n298, NR298) <= 0) return 0;
	int ok298 = run298();
	if(ok298 < 0) return say(RED, "Pas assez de memoire"), 0;
	layout298();
	{
		int nb = 0;
		for(int r = 0; r < g_n298; r++) nb += g_bcount[r];
		logf_("# 0298: %d runs, %d boxes, %d drawn by the microprogram, %.0f VU pairs; hand0298 on the CPU: %d/%d runs give Play!'s results (36 expected: P pipeline, see NOTES.md)",
		      g_n298, nb, g_npk, g_pairs298, ok298, g_n298);
		say(GREY, "0298 : %d executions, %d boites ; programme sur CPU : %d/%d justes", g_n298, nb, ok298, g_n298);
	}

	if(!gxm_init()) return 0;
	logf_("# gxm ready");
	g_vb = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, sizeof(vtx_b) * g_nvert + 64, SCE_GXM_MEMORY_ATTRIB_READ);
	g_va = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, sizeof(vtx_a) * g_nvert + 64, SCE_GXM_MEMORY_ATTRIB_READ);
	g_idx = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 2 * g_nidx + 128, SCE_GXM_MEMORY_ATTRIB_READ);
	g_quad = gpu_alloc(SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 4096, SCE_GXM_MEMORY_ATTRIB_READ);
	g_quadIdx = (uint16_t*)(g_quad + 8);
	g_K = memalign(16, sizeof(float) * G_N * 4 * g_ndraw);
	g_vbS = memalign(64, sizeof(vtx_b) * g_nvert + 64);
	g_vaS = memalign(64, sizeof(vtx_a) * g_nvert + 64);
	g_idxS = memalign(64, 2 * g_nidx + 128);
	if(!g_vb || !g_va || !g_idx || !g_quad || !g_K || !g_vbS || !g_vaS || !g_idxS) return say(RED, "Memoire (sommets)"), 0;
	if(!textures_init() || !init298() || !frame_init()) return 0;
	copy_consts(g_KA);
	for(int k = 0; k < 4; k++)
	{
		/* the PS2 screen, texture 1:1 at 640x448 */
		vtx_a* q = &g_quad[k];
		q->xyz[0] = (k & 1) ? PS2_X0 + PS2_W : PS2_X0;
		q->xyz[1] = (k & 2) ? PS2_Y0 + PS2_H : PS2_Y0;
		q->xyz[2] = 1000.0f;
		q->stq[0] = (k & 1) ? PS2_W / 256.0f : 0.0f, q->stq[1] = (k & 2) ? PS2_H / 256.0f : 0.0f, q->stq[2] = 1.0f;
		q->rgba[0] = 100, q->rgba[1] = 90, q->rgba[2] = 80, q->rgba[3] = 128;
		g_quadIdx[k] = (uint16_t)k;
	}

	/* CPU side of each path, for one bench frame, several ways (us):
	 * 0 GPU path straight into GPU memory (first bench), 1 into cached
	 * memory, 2 copy of that to GPU memory, 3-5 constants / vertices /
	 * indices alone (cached), 6 vertices with the VU memory hot (second
	 * pass), 7 CPU path packet straight into GPU memory, 8 into cached
	 * memory, 9 copy */
	enum { T_UNC, T_CACHED, T_COPYB, T_CONST, T_VERT, T_IDX, T_HOT, T_CONV_UNC, T_CONV_CACHED, T_COPYA, NT };
	double tc[NT] = {0};
	prep_frame(g_vb, g_idx);
	prep_frame(g_vbS, g_idxS);
	conv_frame(g_va);
	conv_frame(g_vaS);
	for(int d = 0; d < g_ndraw; d++) ntri += g_icount[d] / 3;
	const int NIT = 20;
	for(int i = 0; i < NIT; i++)
	{
		uint64_t t[NT + 1];
		t[0] = now_us();
		prep_frame(g_vb, g_idx);
		t[1] = now_us();
		prep_frame(g_vbS, g_idxS);
		t[2] = now_us();
		copy_b();
		t[3] = now_us();
		prep_part(0, g_vbS, g_idxS);
		t[4] = now_us();
		prep_part(1, g_vbS, g_idxS);
		t[5] = now_us();
		prep_part(2, g_vbS, g_idxS);
		t[6] = now_us();
		prep_part(3, g_vbS, g_idxS);
		t[7] = now_us();
		conv_frame(g_va);
		t[8] = now_us();
		conv_frame(g_vaS);
		t[9] = now_us();
		copy_a();
		t[10] = now_us();
		for(int k = 0; k < NT; k++) tc[k] += (double)(t[k + 1] - t[k]);
	}
	for(int k = 0; k < NT; k++) tc[k] /= NIT;
	tc[T_HOT] -= tc[T_VERT]; /* second pass alone */
	const double t_prep = fmin(tc[T_UNC], tc[T_CACHED] + tc[T_COPYB]);
	const double t_conv = fmin(tc[T_CONV_UNC], tc[T_CONV_CACHED] + tc[T_COPYA]);
	const double pairs_frame = COPIES * g_pairs;
	const double t_vu = pairs_frame * CPP_0338 / g_mhz; /* us, measured by the VU1 bench */
	logf_("# bench frame: %d draws, %d vertices, %ld triangles, %.0f VU pairs (a city frame: %.0f-%.0f pairs of this group)", g_ndraw, g_nvert,
	      ntri, pairs_frame, SHARE_0338 * PAIRS_LO, SHARE_0338 * PAIRS_HI);
	logf_("cpu gpu-path prep: straight to GPU memory %.1f us; to cached memory %.1f us + copy %.1f us (constants %.1f, vertices %.1f, indices %.1f; vertices with hot VU memory %.1f)",
	      tc[T_UNC], tc[T_CACHED], tc[T_COPYB], tc[T_CONST], tc[T_VERT], tc[T_IDX], tc[T_HOT]);
	logf_("cpu cpu-path packet->vertices: straight to GPU memory %.1f us; to cached memory %.1f us + copy %.1f us; microprogram %.1f us (%.2f cycles/pair, VU1 bench)",
	      tc[T_CONV_UNC], tc[T_CONV_CACHED], tc[T_COPYA], t_vu, CPP_0338);
	logf_("cpu best: gpu-path prep %.1f us, cpu-path packet->vertices %.1f us", t_prep, t_conv);
	say(WHITE, "Image du banc : %d sommets, %ld triangles, %d dessins", g_nvert, ntri, g_ndraw);
	say(YELLOW, "Preparation voie GPU : %.2f ms directe, %.2f ms par memoire cachee + copie", tc[T_UNC] / 1000, (tc[T_CACHED] + tc[T_COPYB]) / 1000);
	say(GREY, "  (constantes %.2f, sommets %.2f, indices %.2f ; sommets, memoire VU chaude %.2f)", tc[T_CONST] / 1000, tc[T_VERT] / 1000,
	    tc[T_IDX] / 1000, tc[T_HOT] / 1000);

	if(!shaders_init()) return 0;
	const double frame_us = 1e6 / 30;
	logf_("# res test submit_us serial_us piped_us");

	/* ==== 0338: checks, 960x544 ==== */
	logf_("# check images 0338");
	if(!check_images("0338", FP_FLAT, draw_copy, draw_light, g_nbt)) say(RED, "(les mesures continuent)");
	check_images("0338", FP_TEX, draw_copy, draw_light, g_nbt);
	g_fp = FP_TEX;
	g_depthTest = 0;
	const struct gt e960 = measure(3, 0, NULL);
	g_depthTest = 1;
	g_first = 0, g_last = g_ndraw;
	struct gt t338[4] = {measure(3, 0, draw_light), measure(3, 1, draw_light), measure(3, 0, draw_copy), measure(3, 1, draw_copy)};
	static const char* n338[4] = {"gpu_path", "gpu_path_vertex_only", "cpu_path", "cpu_path_vertex_only"};
	logf_("960x544 empty %.1f %.1f %.1f", e960.submit, e960.serial, e960.piped);
	for(int t = 0; t < 4; t++) logf_("960x544 %s %.1f %.1f %.1f", n338[t], t338[t].submit, t338[t].serial, t338[t].piped);
	{
		double cpu_b = t_prep + t338[0].submit, cpu_a = t_vu + t_conv + t338[2].submit;
		double gpu_add = (t338[1].serial - t338[1].submit) - (t338[3].serial - t338[3].submit);
		logf_("# summary 0338 (960x544): cpu per frame cpu-path %.1f us (microprogram %.1f + packet %.1f + submit %.1f), gpu-path %.1f us (prep %.1f + submit %.1f); gpu vertex time added %.1f us; bench frame = %.2f-%.2f city frames",
		      cpu_a, t_vu, t_conv, t338[2].submit, cpu_b, t_prep, t338[0].submit, gpu_add, pairs_frame / (SHARE_0338 * PAIRS_HI),
		      pairs_frame / (SHARE_0338 * PAIRS_LO));
		say(YELLOW, "0338 : CPU voie CPU %.2f ms, voie GPU %.2f ms ; GPU +%.2f ms", cpu_a / 1000, cpu_b / 1000, gpu_add / 1000);
	}

	/* ==== 0298: CPU side, checks, 960x544 ==== */
	if(!g_vpBox) goto city;
	prep298();
	conv298();
	double t_prep298 = 0, t_conv298 = 0;
	for(int i = 0; i < 20; i++)
	{
		uint64_t t0 = now_us();
		prep298();
		uint64_t t1 = now_us();
		conv298();
		uint64_t t2 = now_us();
		t_prep298 += (double)(t1 - t0), t_conv298 += (double)(t2 - t1);
	}
	t_prep298 /= 20, t_conv298 /= 20;
	const double pairs298 = COPIES298 * g_pairs298, t_vu298 = pairs298 * CPP_0298 / g_mhz;
	{
		int nbox = 0, ntri = 0;
		for(int d = 0; d < g_nd298; d++) nbox += g_bcount[d % g_n298], ntri += g_icount298[d] / 3;
		logf_("# 0298 bench frame: %d draws, %d boxes (%d vertices for the GPU path), CPU path %d vertices %d triangles, %.0f VU pairs (a city frame: %.0f-%.0f pairs of this program)",
		      g_nd298, nbox, 12 * nbox, g_nv298, ntri, pairs298, SHARE_0298 * PAIRS_LO, SHARE_0298 * PAIRS_HI);
	}
	logf_("cpu 0298: gpu-path constants %.1f us; cpu-path packet->vertices %.1f us; microprogram %.1f us (%.2f cycles/pair, VU1 bench)", t_prep298,
	      t_conv298, t_vu298, CPP_0298);
	logf_("# check images 0298");
	if(!check_images("0298", FP_FLAT, draw_copy298, draw_box, g_n298)) say(RED, "(les mesures continuent)");
	check_images("0298", FP_TEX, draw_copy298, draw_box, g_n298); /* stays on screen: TRIANGLE / SQUARE */
	{
		static const char* f[2] = {OUT_DIR "box_cpu_tex.raw", OUT_DIR "box_gpu_tex.raw"};
		uint32_t* b[2] = {g_bufA, g_bufB};
		for(int k = 0; k < 2; k++)
		{
			FILE* o = fopen(f[k], "wb");
			if(o) fwrite(b[k], 4, SCREEN_W * SCREEN_H, o), fclose(o);
		}
	}
	g_fp = FP_TEX;
	g_first = 0, g_last = g_nd298;
	struct gt t298[4] = {measure(3, 0, draw_box), measure(3, 1, draw_box), measure(3, 0, draw_copy298), measure(3, 1, draw_copy298)};
	static const char* n298[4] = {"box_gpu_path", "box_gpu_path_vertex_only", "box_cpu_path", "box_cpu_path_vertex_only"};
	for(int t = 0; t < 4; t++) logf_("960x544 %s %.1f %.1f %.1f", n298[t], t298[t].submit, t298[t].serial, t298[t].piped);
	{
		double cpu_b = t_prep298 + t298[0].submit, cpu_a = t_vu298 + t_conv298 + t298[2].submit;
		double gpu_add = (t298[1].serial - t298[1].submit) - (t298[3].serial - t298[3].submit);
		double lo = pairs298 / (SHARE_0298 * PAIRS_HI), hi = pairs298 / (SHARE_0298 * PAIRS_LO);
		logf_("# summary 0298 (960x544): cpu per frame cpu-path %.1f us (microprogram %.1f + packet %.1f + submit %.1f), gpu-path %.1f us (constants %.1f + submit %.1f); gpu vertex time added %.1f us (gpu path piped %.1f, cpu path piped %.1f); bench frame = %.2f-%.2f city frames",
		      cpu_a, t_vu298, t_conv298, t298[2].submit, cpu_b, t_prep298, t298[0].submit, gpu_add, t298[0].piped, t298[2].piped, lo, hi);
		say(YELLOW, "0298 : CPU voie CPU %.2f ms, voie GPU %.2f ms (gagne %.0f %% d'un coeur) ; GPU +%.2f ms", cpu_a / 1000, cpu_b / 1000,
		    100 * (cpu_a - cpu_b) / frame_us / (lo > 0 ? (lo + hi) / 2 : 1), gpu_add / 1000);
	}

	/* ==== a city frame's GS work, 4 resolutions ==== */
city:;
	static const char* nf[3] = {"city_frame_52_changes", "city_frame_2_scenes", "city_52_changes_empty"};
	struct gt tf[4][3];
	for(int r = 0; r < 4; r++)
	{
		logf_("# measuring city frame %dx%d", RES[r][0], RES[r][1]);
		g_fmode = FM_52, tf[r][0] = measure_frame(r);
		g_fmode = FM_2, tf[r][1] = measure_frame(r);
		g_fmode = FM_SWITCH, tf[r][2] = measure_frame(r);
		for(int t = 0; t < 3; t++) logf_("%dx%d %s %.1f %.1f %.1f", RES[r][0], RES[r][1], nf[t], tf[r][t].submit, tf[r][t].serial, tf[r][t].piped);
		say(GREY, "%dx%d : image de ville %.1f ms (2 scenes : %.1f ms ; 52 changements seuls : %.1f ms)", RES[r][0], RES[r][1], tf[r][0].piped / 1000,
		    tf[r][1].piped / 1000, tf[r][2].piped / 1000);
	}
	for(int r = 0; r < 4; r++)
		logf_("# summary city frame %dx%d: GPU per frame (piped) %.1f us with 52 target changes, %.1f us in 2 scenes (changes cost %.1f us, %.1f us each); the 52 changes alone %.1f us; CPU to submit %.1f us",
		      RES[r][0], RES[r][1], tf[r][0].piped, tf[r][1].piped, tf[r][0].piped - tf[r][1].piped, (tf[r][0].piped - tf[r][1].piped) / 52,
		      tf[r][2].piped, tf[r][0].submit);
	say(YELLOW, "Image de ville (GPU) : 640x368 %.1f ms, 720x408 %.1f ms, 960x544 %.1f ms (sur 33)", tf[1][0].piped / 1000, tf[2][0].piped / 1000,
	    tf[3][0].piped / 1000);
	return 1;
}

static int bench_thread(SceSize args, void* argp)
{
	(void)args, (void)argp;
	bench();
	if(g_result) fclose(g_result), g_result = NULL;
	return 0;
}

static void show(uint32_t* base)
{
	SceDisplayFrameBuf fb = {sizeof(fb), base, SCREEN_W, SCE_DISPLAY_PIXELFORMAT_A8B8G8R8, SCREEN_W, SCREEN_H};
	sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
}

int main(void)
{
	SceUID fbid = sceKernelAllocMemBlock("fb", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 0x200000, NULL);
	sceKernelGetMemBlockBase(fbid, (void**)&g_fb);
	for(int i = 0; i < SCREEN_W * SCREEN_H; i++) g_fb[i] = 0xFF201810;
	show(g_fb);
	/* the clocks Vita ports usually ask for (the most a game may use) */
	scePowerSetArmClockFrequency(444);
	scePowerSetBusClockFrequency(222);
	scePowerSetGpuClockFrequency(222);
	scePowerSetGpuXbarClockFrequency(166);
	g_mhz = scePowerGetArmClockFrequency();
	say(WHITE, "SM2 GPU bench : le programme VU1 0338 calcule par le GPU de la Vita");
	say(GREY, "CPU %d MHz, bus %d MHz, GPU %d MHz (crossbar %d MHz)", g_mhz, scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(),
	    scePowerGetGpuXbarClockFrequency());
	SceUID th = sceKernelCreateThread("bench", bench_thread, 0x10000100, 4 << 20, 0, 0, NULL);
	if(th < 0)
		say(RED, "Thread impossible (%08X)", th);
	else
	{
		sceKernelStartThread(th, 0, NULL);
		sceKernelWaitThreadEnd(th, NULL, NULL);
		sceKernelDeleteThread(th);
	}
	say(WHITE, "Fini : " OUT_DIR "result.txt. TRIANGLE image GPU, CARRE image CPU,");
	say(WHITE, "ROND ce texte, START quitter.");
	SceCtrlData pad;
	for(;;)
	{
		sceKernelDelayThread(30000);
		sceCtrlPeekBufferPositive(0, &pad, 1);
		if(pad.buttons & SCE_CTRL_START) break;
		if(pad.buttons & SCE_CTRL_TRIANGLE && g_bufB) show(g_bufB);
		if(pad.buttons & SCE_CTRL_SQUARE && g_bufA) show(g_bufA);
		if(pad.buttons & SCE_CTRL_CIRCLE) show(g_fb);
	}
	sceKernelExitProcess(0);
	return 0;
}
