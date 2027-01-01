/* Mac check of the GPU version of VU1 group 0338, before the Vita:
 * the vertex shader bodies (vs_light.inc, vs_copy.inc) compiled as C++ run
 * over the captured batches, fed exactly as the Vita feeds the GPU
 * (pack.h: batch list, constants, vertices, indices), and compared with what
 * the microprogram gave in Play! (memOut):
 *   - screen X, Y (12.4 fixed point), Z, S*q, T*q, q, RGB of every vertex,
 *   - the CPU path (Play!'s GIF packet through vs_copy) against the GPU
 *     path (vs_light), as positions on screen and colours.
 * usage: refcheck caps-0338.bin caps-0288.bin caps-0308.bin */
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "cg_cpu.h"

static int close_rel(float a, float b, float tol) { return fabsf(a - b) <= tol * fmaxf(fmaxf(fabsf(a), fabsf(b)), 1e-6f); }

int main(int argc, char** argv)
{
	std::vector<run_t> runs;
	static cap_t tmp;
	for(int a = 1; a < argc; a++)
	{
		FILE* f = fopen(argv[a], "rb");
		if(!f) return fprintf(stderr, "cannot open %s\n", argv[a]), 2;
		while(fread(&tmp, sizeof(tmp), 1, f) == 1)
		{
			runs.emplace_back();
			run_t& r = runs.back();
			memcpy(&r, &tmp, offsetof(cap_t, micro));
			memcpy(r.memIn, tmp.memIn, 16384);
			memcpy(r.memOut, tmp.memOut, 16384);
		}
		fclose(f);
	}
	long nv = 0, ntri = 0, nb = 0;
	long bad_xy = 0, bad_z = 0, bad_stq = 0, bad_rgb = 0, rgb_off1 = 0, bad_ab = 0, exact_xy = 0, exact_z = 0;
	double max_xy = 0, max_ab_px = 0, max_ab_col = 0;
	float vp[4];
	gs_to_clip(vp);
	float KA[8];
	copy_consts(KA);
	for(size_t r = 0; r < runs.size(); r++)
	{
		const run_t& c = runs[r];
		int32_t bl[8];
		int n = run_batches(&c, bl);
		for(int i = 0; i < n; i++)
		{
			batch_t bt;
			batch_info(&c, (int)r, bl[i], &bt);
			nb++;
			alignas(16) float K[G_N * 4];
			batch_consts(&c, K);
			std::vector<vtx_b> vb(bt.n);
			std::vector<vtx_a> va(bt.n);
			prep_batch(c.memIn, &bt, vb.data());
			conv_batch(c.memOut, &bt, va.data()); /* Play!'s packet */
			std::vector<uint16_t> idx(3 * bt.n);
			ntri += batch_indices(c.memIn, &bt, 0, idx.data()) / 3;
			for(int k = 0; k < bt.n; k++, nv++)
			{
				const vtx_b& v = vb[k];
				float4 pos, col;
				float3 stq;
				vs_light(float3(v.pos[0], v.pos[1], v.pos[2]), float2(v.st[0], v.st[1]), float3(v.nrm[0], v.nrm[1], v.nrm[2]),
				         float3(v.col[0], v.col[1], v.col[2]), (const float4*)K, pos, col, stq);
				/* back to the GS packet's units */
				float X = ((pos.x / pos.w) - vp[1]) / vp[0], Y = ((pos.y / pos.w) - vp[3]) / vp[2];
				float Z = pos.z / pos.w / PS2_ZS;
				const uint32_t* o1 = c.memOut + ((bt.b + 1 + 3 * k) & 0x3FF) * 4;
				const int32_t* o3 = (const int32_t*)c.memOut + ((bt.b + 3 + 3 * k) & 0x3FF) * 4;
				double dx = fabs(X * 16 - o3[0]), dy = fabs(Y * 16 - o3[1]);
				if(dx > max_xy) max_xy = dx;
				if(dy > max_xy) max_xy = dy;
				if(dx > 2 || dy > 2) bad_xy++;
				if(dx < 0.05 && dy < 0.05) exact_xy++;
				if(fabsf(Z - (float)o3[2]) < 0.05f) exact_z++;
				if(fabsf(Z - (float)o3[2]) > 2 && !close_rel(Z, (float)o3[2], 1e-4f)) bad_z++;
				/* S*q, T*q, q as the GS gets them, whichever way the shader
				 * hands them over (S, T, 1 with w, or S*q, T*q, q with w = 1) */
				float sq = stq.x / pos.w, tq = stq.y / pos.w, q = stq.z / pos.w;
				if(!close_rel(sq, bits_f(o1[0]), 1e-4f) || !close_rel(tq, bits_f(o1[1]), 1e-4f) || !close_rel(q, bits_f(o1[2]), 1e-4f))
					bad_stq++;
				int cr[3] = {(int)lrintf(col.x * 255), (int)lrintf(col.y * 255), (int)lrintf(col.z * 255)};
				for(int l = 0; l < 3; l++)
				{
					int d = abs(cr[l] - (int)o1[4 + l]);
					if(d == 1) rgb_off1++;
					if(d > 1) bad_rgb++;
				}
				if(nv < 3 || getenv("REFCHECK_VERBOSE"))
					printf("v%ld X %.3f/%.3f Y %.3f/%.3f Z %.1f/%d S*q %g/%g q %g/%g RGB %d,%d,%d/%u,%u,%u\n", nv, X, o3[0] / 16.0, Y,
					       o3[1] / 16.0, Z, o3[2], sq, bits_f(o1[0]), q, bits_f(o1[2]), cr[0], cr[1], cr[2], o1[4], o1[5], o1[6]);
				/* CPU path (Play!'s packet through vs_copy) against the GPU path */
				const vtx_a& a = va[k];
				float4 pa, ca;
				float3 sa;
				vs_copy(float3(a.xyz[0], a.xyz[1], a.xyz[2]), float3(a.stq[0], a.stq[1], a.stq[2]),
				        float4(a.rgba[0] / 255.0f, a.rgba[1] / 255.0f, a.rgba[2] / 255.0f, a.rgba[3] / 255.0f), (const float4*)KA, pa, ca, sa);
				/* screen pixels at 960 x 544 */
				double ex = fabs(pa.x / pa.w - pos.x / pos.w) * 480, ey = fabs(pa.y / pa.w - pos.y / pos.w) * 272;
				double ec = fmax(fmax(fabs(ca.x - col.x), fabs(ca.y - col.y)), fabs(ca.z - col.z)) * 255;
				double es = fmax(fabs(sa.x / sa.z - stq.x / stq.z), fabs(sa.y / sa.z - stq.y / stq.z));
				if(ex > max_ab_px) max_ab_px = ex;
				if(ey > max_ab_px) max_ab_px = ey;
				if(ec > max_ab_col) max_ab_col = ec;
				if(ex > 0.1 || ey > 0.1 || ec > 1.01 || es > 1e-3) bad_ab++;
			}
		}
	}
	printf("%zu runs, %ld batches, %ld vertices, %ld triangles\n", runs.size(), nb, nv, ntri);
	printf("shader vs Play!: X/Y off by more than 2/16 pixel %ld (max %.3f/16), Z %ld, S*q/T*q/q %ld, RGB off by 1: %ld, by more: %ld\n",
	       bad_xy, max_xy, bad_z, bad_stq, rgb_off1, bad_rgb);
	printf("shader vs Play!, same 12.4 / integer value: X and Y %ld of %ld, Z %ld\n", exact_xy, nv, exact_z);
	printf("CPU path vs GPU path: vertices apart %ld (max %.4f pixel at 960x544, colour %.2f levels)\n", bad_ab, max_ab_px, max_ab_col);
	int ok = !bad_xy && !bad_z && !bad_stq && !bad_rgb && !bad_ab;
	printf("%s\n", ok ? "OK" : "DIFFERENCES");
	return ok ? 0 : 1;
}
