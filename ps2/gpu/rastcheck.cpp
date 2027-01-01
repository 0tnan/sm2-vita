/* Mac replay of the bench's image check (check_images in gpubench.c): the
 * 75 captured batches drawn once, in order, at 960 x 544 with a 16-bit depth
 * buffer (cleared to 0, test GEQUAL), by the CPU path (vs_copy over Play!'s
 * packet) and by the GPU path (vs_light), through a plain software
 * rasterizer and the bench's fragment shader for the check (fs_flat.cg:
 * vertex colour x 2; RASTCHECK_PATTERN=1: the first bench's fs.cg, colour x
 * a smooth pattern of S/Q, T/Q, 2 sines a pixel; RASTCHECK_TEX=1: fs_tex.cg,
 * the bench's facade texture x colour x 2, bilinear, repeat; with
 * RASTCHECK_POINT=1 too: nearest texel). Prints the same
 * difference histogram as the Vita, and says where the differing pixels come
 * from:
 *   - "other surface": the two paths keep a different triangle at that pixel
 *     (depth tie between overlapping batches, or an edge pixel),
 *   - "same surface": same triangle, different colour (interpolation).
 * usage: rastcheck caps-0338.bin caps-0288.bin caps-0308.bin */
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "cg_cpu.h"
#include "facade.h"

enum { W = 960, H = 544 };

struct SV
{
	float x, y, z; /* screen pixels, depth 0..1 */
	float iw;      /* 1/w (perspective) */
	float a[6];    /* r g b s t q, divided by w */
};

struct Target
{
	std::vector<uint16_t> depth = std::vector<uint16_t>(W * H, 0);
	std::vector<uint32_t> rgb = std::vector<uint32_t>(W * H, 0x202020);
	std::vector<int> owner = std::vector<int>(W * H, -1);
	std::vector<float> s = std::vector<float>(W * H, 0), t = std::vector<float>(W * H, 0); /* texture coordinates */
};

static uint32_t g_tex[256 * 256];

static uint32_t sample(float s, float t) /* bilinear, repeat, texel centres at (i + 0.5) / 256 */
{
	static const int point = getenv("RASTCHECK_POINT") != nullptr; /* nearest texel instead */
	if(point) return g_tex[((int)floorf(t * 256.0f) & 255) * 256 + ((int)floorf(s * 256.0f) & 255)];
	float u = s * 256.0f - 0.5f, v = t * 256.0f - 0.5f;
	float fu = floorf(u), fv = floorf(v);
	int x0 = (int)fu, y0 = (int)fv;
	float ax = u - fu, ay = v - fv;
	uint32_t o = 0;
	for(int k = 0; k < 32; k += 8)
	{
		auto tx = [&](int x, int y) { return (float)((g_tex[(y & 255) * 256 + (x & 255)] >> k) & 0xFF); };
		float c = (tx(x0, y0) * (1 - ax) + tx(x0 + 1, y0) * ax) * (1 - ay) + (tx(x0, y0 + 1) * (1 - ax) + tx(x0 + 1, y0 + 1) * ax) * ay;
		o |= (uint32_t)lrintf(c) << k;
	}
	return o;
}

static SV to_screen(float4 pos, float4 col, float3 stq)
{
	SV v;
	v.iw = 1.0f / pos.w;
	v.x = (pos.x * v.iw + 1.0f) * (W * 0.5f);
	v.y = (1.0f - pos.y * v.iw) * (H * 0.5f);
	v.z = pos.z * v.iw;
	float a[6] = {col.x, col.y, col.z, stq.x, stq.y, stq.z};
	for(int k = 0; k < 6; k++) v.a[k] = a[k] * v.iw;
	return v;
}

static uint32_t shade(const float* a /* r g b s t q */)
{
	float s = a[3] / a[5], t = a[4] / a[5];
	static const int tex = getenv("RASTCHECK_TEX") != nullptr;
	if(tex)
	{
		uint32_t tx = sample(s, t), o = 0;
		for(int k = 0; k < 3; k++)
		{
			float c = ((tx >> (8 * k)) & 0xFF) / 255.0f * a[k] * 2.0f;
			c = c < 0 ? 0 : c > 1 ? 1 : c;
			o |= (uint32_t)lrintf(c * 255.0f) << (8 * k);
		}
		return o;
	}
	static const int pattern = getenv("RASTCHECK_PATTERN") != nullptr; /* the first bench's test pattern */
	float pat = pattern ? 0.75f + 0.25f * sinf(s * 6.2831853f) * sinf(t * 6.2831853f) : 1.0f;
	uint32_t o = 0;
	for(int k = 0; k < 3; k++)
	{
		float c = a[k] * 2.0f * pat;
		c = c < 0 ? 0 : c > 1 ? 1 : c;
		o |= (uint32_t)lrintf(c * 255.0f) << (8 * k);
	}
	return o;
}

static float edge(const SV& a, const SV& b, float px, float py) { return (b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x); }

static void tri(Target& t, SV v0, SV v1, SV v2, int id)
{
	float area = edge(v0, v1, v2.x, v2.y);
	if(area == 0) return;
	if(area < 0) std::swap(v1, v2), area = -area;
	int x0 = (int)floorf(fminf(fminf(v0.x, v1.x), v2.x)), x1 = (int)ceilf(fmaxf(fmaxf(v0.x, v1.x), v2.x));
	int y0 = (int)floorf(fminf(fminf(v0.y, v1.y), v2.y)), y1 = (int)ceilf(fmaxf(fmaxf(v0.y, v1.y), v2.y));
	x0 = x0 < 0 ? 0 : x0, y0 = y0 < 0 ? 0 : y0, x1 = x1 > W ? W : x1, y1 = y1 > H ? H : y1;
	for(int y = y0; y < y1; y++)
		for(int x = x0; x < x1; x++)
		{
			float px = x + 0.5f, py = y + 0.5f;
			float b0 = edge(v1, v2, px, py), b1 = edge(v2, v0, px, py), b2 = edge(v0, v1, px, py);
			if(b0 < 0 || b1 < 0 || b2 < 0) continue;
			b0 /= area, b1 /= area, b2 /= area;
			float z = b0 * v0.z + b1 * v1.z + b2 * v2.z;
			int d = (int)lrintf(z * 65535.0f);
			d = d < 0 ? 0 : d > 65535 ? 65535 : d;
			int i = y * W + x;
			if(d < t.depth[i]) continue;
			float iw = b0 * v0.iw + b1 * v1.iw + b2 * v2.iw, a[6];
			for(int k = 0; k < 6; k++) a[k] = (b0 * v0.a[k] + b1 * v1.a[k] + b2 * v2.a[k]) / iw;
			t.depth[i] = (uint16_t)d;
			t.rgb[i] = shade(a);
			t.s[i] = a[3] / a[5], t.t[i] = a[4] / a[5];
			t.owner[i] = id;
		}
}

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
	{
		static uint8_t p8[256 * 256];
		static uint32_t pal[256];
		facade_fill(p8, pal, g_tex);
	}
	float KA[8];
	copy_consts(KA);
	Target ta, tb;
	int ntri = 0;
	for(size_t r = 0; r < runs.size(); r++)
	{
		const run_t& c = runs[r];
		int32_t bl[8];
		int n = run_batches(&c, bl);
		for(int i = 0; i < n; i++)
		{
			batch_t bt;
			batch_info(&c, (int)r, bl[i], &bt);
			alignas(16) float K[G_N * 4];
			batch_consts(&c, K);
			std::vector<vtx_b> vb(bt.n);
			std::vector<vtx_a> va(bt.n);
			prep_batch(c.memIn, &bt, vb.data());
			conv_batch(c.memOut, &bt, va.data());
			std::vector<SV> sa(bt.n), sb(bt.n);
			for(int k = 0; k < bt.n; k++)
			{
				float4 pos, col;
				float3 stq;
				const vtx_b& v = vb[k];
				vs_light(float3(v.pos[0], v.pos[1], v.pos[2]), float2(v.st[0], v.st[1]), float3(v.nrm[0], v.nrm[1], v.nrm[2]),
				         float3(v.col[0], v.col[1], v.col[2]), (const float4*)K, pos, col, stq);
				sb[k] = to_screen(pos, col, stq);
				const vtx_a& u = va[k];
				vs_copy(float3(u.xyz[0], u.xyz[1], u.xyz[2]), float3(u.stq[0], u.stq[1], u.stq[2]),
				        float4(u.rgba[0] / 255.0f, u.rgba[1] / 255.0f, u.rgba[2] / 255.0f, u.rgba[3] / 255.0f), (const float4*)KA, pos, col, stq);
				sa[k] = to_screen(pos, col, stq);
			}
			std::vector<uint16_t> idx(3 * bt.n);
			int m = batch_indices(c.memIn, &bt, 0, idx.data());
			for(int j = 0; j < m; j += 3, ntri++)
			{
				tri(ta, sa[idx[j]], sa[idx[j + 1]], sa[idx[j + 2]], ntri);
				tri(tb, sb[idx[j]], sb[idx[j + 1]], sb[idx[j + 2]], ntri);
			}
		}
	}
	long cov_a = 0, cov_b = 0, hist[5] = {0}, far_other = 0, far_same = 0, far_edge = 0, far_tie = 0, maxd = 0;
	double sum = 0;
	for(int i = 0; i < W * H; i++)
	{
		uint32_t a = ta.rgb[i], b = tb.rgb[i];
		cov_a += ta.owner[i] >= 0, cov_b += tb.owner[i] >= 0;
		int d = 0;
		for(int s = 0; s < 24; s += 8)
		{
			int e = abs((int)((a >> s) & 0xFF) - (int)((b >> s) & 0xFF));
			if(e > d) d = e;
		}
		if(ta.owner[i] >= 0 || tb.owner[i] >= 0) sum += d;
		if(d > maxd) maxd = d;
		hist[d == 0 ? 0 : d <= 2 ? 1 : d <= 8 ? 2 : d <= 32 ? 3 : 4]++;
		if(d > 8)
		{
			if(ta.owner[i] == tb.owner[i])
				far_same++;
			else
			{
				far_other++;
				if(ta.owner[i] < 0 || tb.owner[i] < 0)
					far_edge++; /* covered in one path only */
				else if(abs((int)ta.depth[i] - (int)tb.depth[i]) <= 64)
					far_tie++; /* two surfaces at (nearly) the same depth */
			}
		}
	}
	/* texture coordinates of the two paths, where both keep the same triangle */
	double max_st = 0, max_dtex = 0, sum_dtex = 0;
	long n_same = 0, n_halftexel = 0;
	for(int i = 0; i < W * H; i++)
		if(ta.owner[i] >= 0 && ta.owner[i] == tb.owner[i])
		{
			max_st = fmax(max_st, fmax(fabs(ta.s[i]), fabs(ta.t[i])));
			double dt = 256.0 * fmax(fabs(ta.s[i] - tb.s[i]), fabs(ta.t[i] - tb.t[i]));
			max_dtex = fmax(max_dtex, dt), sum_dtex += dt, n_same++;
			n_halftexel += dt > 0.5;
		}
	long cov = cov_a > cov_b ? cov_a : cov_b;
	printf("texture coordinates (same triangle in both paths, %ld pixels): |S|,|T| up to %.1f (x 256 texels); paths apart by %.4f texel on average, %.3f at most, more than half a texel at %ld pixels\n",
	       n_same, max_st, n_same ? sum_dtex / n_same : 0, max_dtex, n_halftexel);
	printf("software raster 960x544, %d triangles: covered pixels cpu %ld gpu %ld; max channel difference: 0 %ld, 1-2 %ld, 3-8 %ld, 9-32 %ld, >32 %ld; mean %.3f over covered; max %ld\n",
	       ntri, cov_a, cov_b, hist[0], hist[1], hist[2], hist[3], hist[4], cov ? sum / cov : 0, maxd);
	printf("pixels off by more than 8 levels: %ld (%.2f %% of covered): other surface kept %ld (covered by one path only %ld, depths within 64/65536 %ld), same surface %ld\n",
	       hist[3] + hist[4], cov ? 100.0 * (hist[3] + hist[4]) / cov : 0, far_other, far_edge, far_tie, far_same);
	return 0;
}
