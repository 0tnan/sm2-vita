/* Mac check of the GPU version of VU1 program 0x0298 (upright boxes): the
 * vertex shader body (vs_box.inc) compiled as C++, fed as the Vita feeds
 * the GPU (pack0298.h: template, box list read from VU memory as 16-bit
 * integers, constants), against the packets of ../vu/hand0298.c, caught at
 * each XGKICK (HAND_ON_KICK): drawn or not, X, Y (12.4), Z, S*q, T*q, q, RGB
 * of every vertex. Also checks that every box field fits the 16 bits the GPU
 * reads. hand0298 gives Play!'s bits on 36 of the 40 runs (one T*q in the
 * 4 others, see ../NOTES.md).
 * usage: refcheck0298 caps-0298.bin */
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "cg_cpu.h"
#include "pack0298.h"

#include "vs_box_fn.inc"

static void vs_box(float4 aSel, float4 aSt, float2 aPXZ, float aPY, float aH, float aSin, float aCos, float aW, float aD, float aSo0, float aSo1,
                   const float4* K, float4& oPos, float4& oCol, float3& oSTQ)
{
#include "vs_box.inc"
}

/* packets caught at each box kick */
static std::vector<std::vector<uint32_t>> g_pk;
extern "C" void on_kick(void* s, uint32_t* mem, int32_t pk)
{
	(void)s;
	std::vector<uint32_t> p(4 * 37);
	for(int k = 0; k < 37; k++) memcpy(&p[4 * k], mem + ((pk + k) & 0x3FF) * 4, 16);
	g_pk.push_back(p);
}
extern "C" void run_hand0298(const uint32_t vf[32][4], const uint32_t vi[16], uint32_t* mem, uint32_t addr);

static int close_rel(float a, float b, float tol) { return fabsf(a - b) <= tol * fmaxf(fmaxf(fabsf(a), fabsf(b)), 1e-6f); }

int main(int argc, char** argv)
{
	if(argc < 2) return fprintf(stderr, "usage: refcheck0298 caps-0298.bin\n"), 2;
	FILE* f = fopen(argv[1], "rb");
	if(!f) return fprintf(stderr, "cannot open %s\n", argv[1]), 2;
	static cap_t tmp;
	std::vector<run_t> runs;
	while(fread(&tmp, sizeof(tmp), 1, f) == 1)
	{
		runs.emplace_back();
		run_t& r = runs.back();
		memcpy(&r, &tmp, offsetof(cap_t, micro));
		memcpy(r.memIn, tmp.memIn, 16384);
		memcpy(r.memOut, tmp.memOut, 16384);
	}
	fclose(f);
	long nbox = 0, ndrawn = 0, nv = 0, bad_draw = 0, bad_xy = 0, bad_z = 0, bad_stq = 0, rgb1 = 0, bad_rgb = 0, exact_xy = 0, wide = 0, nkick_bad = 0;
	double max_xy = 0;
	float zmin = 1e30f, zmax = 0;
	static uint32_t mem[4096] __attribute__((aligned(16)));
	float vp[4];
	gs_to_clip(vp);
	for(size_t r = 0; r < runs.size(); r++)
	{
		const run_t& c = runs[r];
		memcpy(mem, c.memIn, 16384);
		g_pk.clear();
		run_hand0298(c.in.vf, c.in.vi, mem, c.addr);
		int first, n = box_list(&c, &first);
		alignas(16) float K[B_N * 4];
		box_consts(&c, K);
		size_t next = 0;
		for(int b = 0; b < n; b++, nbox++)
		{
			const uint32_t* it = c.memIn + ((first + 4 * b) & 0x3FF) * 4;
			for(int l = 4; l < 16; l++)
				if(l < 8 || l >= 12) wide += it[l] > 0xFFFF;
			float pxz[2];
			memcpy(pxz, it, 8);
			/* what the GPU reads: 16-bit unsigned fields */
			float f16[8];
			for(int l = 0; l < 4; l++) f16[l] = (float)(it[4 + l] & 0xFFFF), f16[4 + l] = (float)(it[12 + l] & 0xFFFF);
			float4 pos[12], col[12];
			float3 stq[12];
			int gone = 0;
			for(int k = 0; k < 12; k++)
			{
				const vtx_t& t = BOX_TEMPLATE[k];
				vs_box(float4(t.sel[0], t.sel[1], t.sel[2], t.sel[3]), float4(t.st[0], t.st[1], t.st[2], t.st[3]), float2(pxz[0], pxz[1]), f16[0], f16[1],
				       f16[2], f16[3], f16[4], f16[5], f16[6], f16[7], (const float4*)K, pos[k], col[k], stq[k]);
				gone += pos[k].x == -2.0f && pos[k].y == -2.0f;
			}
			if(gone != 0 && gone != 12) bad_draw++;
			/* the microprogram: no packet when too close; a packet with every
			 * vertex's ADC set when a corner is outside */
			const uint32_t* pk = nullptr;
			if(next < g_pk.size())
			{
				/* the next packet belongs to this box unless the box was culled:
				 * a culled box is the one the shader calls too close */
				float dxv = K[4 * B_CAM] - pxz[0], dzv = K[4 * B_CAM + 2] - pxz[1], dyv = K[4 * B_CAM + 1] - f16[0];
				float uxv = fmaxf(dyv - f16[1], 0.0f), uyv = fmaxf(f16[0] - K[4 * B_CAM + 1], 0.0f);
				float d2 = ((dxv * dxv + dzv * dzv) + uxv * uxv) + uyv * uyv;
				if(!(d2 - K[4 * B_FN] < 0.0f)) pk = g_pk[next++].data();
			}
			int drawn_vu = 0;
			if(pk)
			{
				for(int k = 0; k < 12; k++)
					if(!(pk[4 * (3 + 3 * k) + 3] & 0x8000)) drawn_vu = 1;
			}
			if((gone == 12) != !drawn_vu) bad_draw++;
			if(!drawn_vu || gone) continue;
			ndrawn++;
			for(int k = 0; k < 12; k++, nv++)
			{
				const uint32_t* o1 = pk + 4 * (1 + 3 * k);
				const int32_t* o3 = (const int32_t*)pk + 4 * (3 + 3 * k);
				float X = (pos[k].x - vp[1]) / vp[0], Y = (pos[k].y - vp[3]) / vp[2], Z = pos[k].z / PS2_ZS;
				double dx = fabs(X * 16 - o3[0]), dy = fabs(Y * 16 - o3[1]);
				max_xy = fmax(max_xy, fmax(dx, dy));
				bad_xy += dx > 2 || dy > 2;
				exact_xy += dx < 0.05 && dy < 0.05;
				if(fabsf(Z - (float)o3[2]) > 2 && !close_rel(Z, (float)o3[2], 1e-4f)) bad_z++;
				zmin = fminf(zmin, (float)o3[2]), zmax = fmaxf(zmax, (float)o3[2]);
				int stq_bad = !close_rel(stq[k].x, bits_f(o1[0]), 1e-4f) || !close_rel(stq[k].y, bits_f(o1[1]), 1e-4f) ||
				              !close_rel(stq[k].z, bits_f(o1[2]), 1e-4f);
				bad_stq += stq_bad;
				int cr[3] = {(int)lrintf(col[k].x * 255), (int)lrintf(col[k].y * 255), (int)lrintf(col[k].z * 255)};
				int rgb_bad = 0;
				for(int l = 0; l < 3; l++)
				{
					int d = abs(cr[l] - (int)(o1[4 + l] & 0xFF));
					rgb1 += d == 1;
					bad_rgb += d > 1, rgb_bad |= d > 1;
				}
				if((stq_bad || rgb_bad || dx > 2 || dy > 2) && (getenv("REFCHECK_VERBOSE") || bad_stq + bad_rgb < 6))
					printf("run %zu box %d v%d: X %.3f/%.3f Y %.3f/%.3f Z %.0f/%d STQ %g,%g,%g / %g,%g,%g RGB %d,%d,%d / %u,%u,%u\n", r, b, k, X,
					       o3[0] / 16.0, Y, o3[1] / 16.0, Z, o3[2], stq[k].x, stq[k].y, stq[k].z, bits_f(o1[0]), bits_f(o1[1]), bits_f(o1[2]),
					       cr[0], cr[1], cr[2], o1[4] & 0xFF, o1[5] & 0xFF, o1[6] & 0xFF);
			}
		}
		if(next != g_pk.size()) nkick_bad++;
	}
	printf("%zu runs, %ld boxes, %ld drawn (%ld vertices); box fields wider than 16 bits: %ld; runs with packets left over: %ld\n", runs.size(), nbox,
	       ndrawn, nv, wide, nkick_bad);
	printf("drawn or not, shader vs microprogram: %ld differ\n", bad_draw);
	printf("shader vs hand0298: X/Y off by more than 2/16 pixel %ld (max %.3f/16, same 12.4 value %ld of %ld), Z %ld (range %.0f..%.0f), S*q/T*q/q %ld, RGB off by 1: %ld, by more: %ld\n",
	       bad_xy, max_xy, exact_xy, nv, bad_z, zmin, zmax, bad_stq, rgb1, bad_rgb);
	int ok = !bad_draw && !bad_xy && !bad_z && !bad_rgb && !wide && !nkick_bad && bad_stq <= 8;
	printf("%s\n", ok ? "OK" : "DIFFERENCES");
	return ok ? 0 : 1;
}
