// meshcheck <captures...>: the port's GS_MESH_VS (its real text) and the constants of ../vu/hand0338.c, on the runs captured
// in the game, against what the PS2's program writes. Built by meshcheck.sh.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "pack.h"
extern "C"
{
#include "../port/vu1/vu_rt.h"
}

typedef float float2 __attribute__((ext_vector_type(2)));
typedef float float3 __attribute__((ext_vector_type(3)));
typedef float float4 __attribute__((ext_vector_type(4)));
static float2 mk2(float a, float b) { return {a, b}; }
static float3 mk3(float a, float b, float c) { return {a, b, c}; }
static float4 mk4(float a, float b, float c, float d) { return {a, b, c, d}; }
static float4 mk4(float3 a, float b) { return {a.x, a.y, a.z, b}; }
static float lo(float a, float b) { return a < b ? a : b; }
static float hi(float a, float b) { return a > b ? a : b; }
static float min(float a, float b) { return lo(a, b); }
static float max(float a, float b) { return hi(a, b); }
static float3 min(float3 a, float3 b) { return {lo(a.x, b.x), lo(a.y, b.y), lo(a.z, b.z)}; }
static float3 max(float3 a, float3 b) { return {hi(a.x, b.x), hi(a.y, b.y), hi(a.z, b.z)}; }
static float4 max(float4 a, float4 b) { return {hi(a.x, b.x), hi(a.y, b.y), hi(a.z, b.z), hi(a.w, b.w)}; }
static float2 floor(float2 a) { return {floorf(a.x), floorf(a.y)}; }
static float3 floor(float3 a) { return {floorf(a.x), floorf(a.y), floorf(a.z)}; }
#include "mesh_vs.inc" // void shader(aPos, aNormal, aSt, aCol, uScale, uDepth, uPlace, uFogs, uMesh, &oPos, &oCol, &oStq)

static bool g_left; // to the automatic translation
extern "C" void vu_auto_0268_6ba3c0d1(vu_state*, uint32_t*, uint32_t) { g_left = true; }
extern "C" void vu_auto_02e8_60030e1e(vu_state*, uint32_t*, uint32_t) { g_left = true; }
extern "C" void vu_hand0268(vu_state*, uint32_t*, uint32_t);
static long g_runs, g_leftRuns, g_registers;
extern "C" void vu_hand0de8(vu_state*, uint32_t*, uint32_t);
extern "C" void vu_ground_constants(const vu_state*, int pass, float32x4_t*);
static void Ground(vu_state*, const uint32_t* mem, int32_t b, int32_t p, int32_t n, int pass);
extern "C" void vu_ground(vu_state* s, const uint32_t* mem, int32_t b, int32_t p, int32_t n) { Ground(s, mem, b, p, n, 0); }
extern "C" void vu_kick(vu_state*, uint32_t*, uint32_t) {}
extern "C" int g_hostMeshPause;
int g_hostMeshPause = 0;
static const run_t* g_run;
static float g_depth;
static int g_blended; // the pass whose colours are there at the end of the run
static long g_vertices, g_batches, g_off[4], g_far[4], g_alpha, g_wide;
extern "C" int vu_mesh(vu_state*, const uint32_t* mem, int32_t b, int32_t p, int32_t n, const float* constants)
{
	g_batches++;
	const uint32_t* out = g_run->memOut;
	float4 k[22];
	memcpy(k, constants, sizeof(k));
	for(int i = 0; i < n; i++)
	{
		auto stn = (const int32_t*)mem + ((b + 1 + 3 * i) & 0x3FF) * 4, pc = (const int32_t*)mem + ((p + 2 * i) & 0x3FF) * 4;
		auto o = out + ((b + 1 + 3 * i) & 0x3FF) * 4;
		if(pc[0] < -32768 || pc[0] > 65535 || pc[1] < -32768 || pc[1] > 65535 || pc[2] < -32768 || pc[2] > 65535 || stn[0] != (int16_t)stn[0] || stn[1] != (int16_t)stn[1]) g_wide++;
		float4 pos, col, stq;
		// a scale and an offset that leave the coordinates of the GS as they are
		shader(mk3(pc[0], pc[1], pc[2]), mk2((uint8_t)stn[5], (uint8_t)stn[6]), mk2(stn[0], stn[1]), mk4((uint8_t)pc[4], (uint8_t)pc[5], (uint8_t)pc[6], (uint8_t)stn[4]),
		       mk4(1, 0, 1, 0), mk4(1, 0, 0, 0), mk4(1, 0, 0, 0), mk4(0, 0.25f, 0, 1), k, pos, col, stq);
		g_vertices++;
		float dx = fabsf(pos.x - (int32_t)o[8]), dy = fabsf(pos.y - (int32_t)o[9]), dz = fabsf(pos.z - (int32_t)o[10]);
		float d[4] = {dx > dy ? dx : dy, dz, 0, 0};
		for(int a = 0; a < 3; a++) d[2] = hi(d[2], fabsf(roundf(col[a] * 255) - (float)(o[4 + a] & 255)));
		for(int a = 0; a < 3; a++) d[3] = hi(d[3], fabsf(stq[a] - ((const float*)o)[a]) / hi(1e-6f, fabsf(((const float*)o)[a])) * 1e5f);
		static const float slack[4] = {1, 1, 1, 1}; // 1/16 pixel, one step of depth, one level, 1/100000
		for(int a = 0; a < 4; a++) g_off[a] += d[a] > 0, g_far[a] += !(d[a] <= slack[a]);
		if(roundf(col.w * 255) != (o[7] & 255) || stq.w != 0.25f) g_alpha++;
	}
	return 1;
}
// a batch of the ground: pass 0 before the program does it, 1 after pass 0 (its positions are floats then, already scaled)
static void Ground(vu_state* s, const uint32_t* mem, int32_t b, int32_t p, int32_t n, int pass)
{
	g_batches++;
	const uint32_t* out = g_run->memOut;
	float4 k[22];
	vu_ground_constants(s, pass, (float32x4_t*)k);
	for(int i = 0; i < n; i++)
	{
		auto st = (const int32_t*)mem + ((b + 1 + 3 * i) & 0x3FF) * 4, place = (const int32_t*)mem + ((p + i) & 0x3FF) * 4;
		auto o = out + ((b + 1 + 3 * i) & 0x3FF) * 4;
		float x = pass ? ((const float*)place)[0] / k[0].x : place[0], z = pass ? ((const float*)place)[2] / k[0].x : place[1];
		if(x != (int16_t)x || z != (int16_t)z || (!pass && (st[0] != (int16_t)st[0] || st[1] != (int16_t)st[1]))) g_wide++;
		if(o[11] & 0x8000 && o[11] == 0xFFFFFFFF) continue; // near a vertex out of sight: not drawn, nor its place defined
		float4 pos, col, stq;
		shader(mk3(x, 0, z), mk2(0, 0), pass ? mk2(0, 0) : mk2(st[0], st[1]), mk4(1, 1, 1, 0), mk4(1, 0, 1, 0), mk4(1, 0, 0, 0), mk4(1, 0, 0, 0), mk4(0, 0.25f, 0, 1), k, pos, col, stq);
		g_vertices++;
		float dx = fabsf(pos.x - (int32_t)o[8]), dy = fabsf(pos.y - (int32_t)o[9]), dz = fabsf(pos.z - (int32_t)o[10]);
		float d[4] = {dx > dy ? dx : dy, dz, 0, 0};
		if(dz > g_depth) g_depth = dz;
		if(pass == g_blended) for(int a = 0; a < 3; a++) d[2] = hi(d[2], fabsf(roundf(col[a] * 255) - (float)(o[4 + a] & 255)));
		if(pass) d[2] = hi(d[2], fabsf(roundf(col.w * 255) - (float)(o[7] & 255)));
		if(!pass) for(int a = 0; a < 3; a++) d[3] = hi(d[3], fabsf(stq[a] - ((const float*)o)[a]) / hi(1e-6f, fabsf(((const float*)o)[a])) * 1e5f);
		static const float slack[4] = {1, 8, 1, 1};
		for(int a = 0; a < 4; a++) g_off[a] += d[a] > 0, g_far[a] += !(d[a] <= slack[a]);
	}
}
int main(int argc, char** argv)
{
	static cap_t cap;
	static run_t run;
	for(int a = 1; a < argc; a++)
	{
		FILE* f = fopen(argv[a], "rb");
		if(!f) return printf("cannot open %s\n", argv[a]), 2;
		while(fread(&cap, sizeof(cap), 1, f) == 1)
		{
			memcpy(&run, &cap, offsetof(cap_t, micro)), memcpy(run.memIn, cap.memIn, 16384), memcpy(run.memOut, cap.memOut, 16384);
			static vu_state s;
			memset(&s, 0, sizeof(s)), memcpy(s.vf, cap.in.vf, 512);
			for(int i = 0; i < 16; i++) s.vi[i] = (int16_t)cap.in.vi[i];
			memcpy(&s.q, &cap.in.q, 4), memcpy(&s.i, &cap.in.i, 4);
			static uint32_t mem[4096] __attribute__((aligned(16)));
			memcpy(mem, cap.memIn, 16384);
			g_run = &run;
			g_runs++, g_left = false;
			if(cap.addr == 0x268 || cap.addr == 0x2E8 || cap.addr == 0x318)
			{
				vu_hand0268(&s, mem, cap.addr);
				if(!g_left)
				{
					for(int i = 1; i < 16; i++) if((int16_t)s.vi[i] != (int16_t)cap.out.vi[i]) g_registers++;
					if(memcmp(&s.vf[11], cap.out.vf[11], 16) || memcmp(&s.i, &cap.out.i, 4)) g_registers++;
					uint32_t b = cap.nkick ? cap.kicks[0] & 0x3FF : 0;
					if(b && memcmp(mem + b * 4, cap.memOut + b * 16, 16)) g_registers++;
				}
			}
			else if(cap.addr == 0xCD0 || cap.addr == 0xDE8)
			{
				// pass A alone, or with B's first batches? The colours say it
				g_blended = 0;
				vu_hand0de8(&s, mem, cap.addr);
				for(int i = 1; i < 12; i++) if(i != 11 && (int16_t)s.vi[i] != (int16_t)cap.out.vi[i]) g_registers++;
			}
			else if(cap.addr == 0x1260)
			{
				g_blended = 1;
				const int32_t b = (int16_t)vgetq_lane_u32(vreinterpretq_u32_f32(s.vf[15]), 0);
				Ground(&s, mem, b, (int16_t)(mem[5] + b + 1), mem[(b & 0x3FF) * 4] & 0x7FFF, 1);
			}
			else vu_prog(&s, mem, cap.addr);
			g_leftRuns += g_left;
		}
		fclose(f);
	}
	printf("%ld strips, %ld vertices, %ld out of 16 bits | not the same bits / too far: place %ld / %ld, depth %ld / %ld, colour %ld / %ld, ST and Q %ld / %ld, alpha or fog %ld\n", g_batches, g_vertices, g_wide,
	       g_off[0], g_far[0], g_off[1], g_far[1], g_off[2], g_far[2], g_off[3], g_far[3], g_alpha);
	if(g_depth) printf("depth: %.0f steps away at most\n", g_depth);
	printf("%ld runs, %ld left to the CPU, %ld registers or tags not as the PS2 leaves them\n", g_runs, g_leftRuns, g_registers);
	return !g_vertices || g_registers || g_far[0] || g_far[1] || g_far[2] || g_far[3] || g_alpha;
}
