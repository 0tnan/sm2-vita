// Random uploads and decodes: gs_swizzle.h against Play!'s pixel accessors.
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../src/gs_swizzle.h"
using namespace GsSwizzle;
static uint32 g_seed = 1;
static uint32 Rand(uint32 n) { g_seed = g_seed * 1664525 + 1013904223; return (g_seed >> 8) % n; }
static std::vector<uint8> a(CGSHandler::RAMSIZE), b(CGSHandler::RAMSIZE), src(1 << 22), out(1 << 22), ref(1 << 22);

template <typename F>
static int Run(const char* name)
{
	typedef typename F::Storage S;
	int bad = 0, dirtyBad = 0, decodeBad = 0, blocks = 0;
	for(int t = 0; t < 4000; t++)
	{
		uint32 ptr = Rand(0x4000) * 256, bw = 1 + Rand(16), w = Rand(3) ? (1 + Rand(8)) * F::BW : 2 + Rand(150) * 2, h = 1 + Rand(70);
		uint32 x0 = Rand(3) ? Rand(4) * F::BW : Rand(64), y0 = Rand(3) ? Rand(6) * F::BH : Rand(80);
		uint32 count = (w * h * F::BITS + 127) / 128 * 128 / F::BITS;
		bool same = Rand(4) == 0; // write what is already there: not dirty
		if(!same) for(uint32 i = 0; i < count * F::BITS / 8; i += 4) { uint32 v = Rand(1 << 24) * 257; memcpy(&src[i], &v, 4); }
		CGsPixelFormats::CPixelIndexor<S> ia(a.data(), ptr, bw);
		uint32 rx = 0, ry = 0, px = 0, py = 0;
		for(int pass = 0; pass < (same ? 2 : 1); pass++)
		{
			rx = ry = px = py = 0;
			for(uint32 from = 0; from < count;)
			{
				uint32 n = std::min(count - from, (Rand(2) ? 100000u : (1 + Rand(300)) * 128u / F::BITS));
				bool d = false;
				for(uint32 i = 0; i < n; i++)
				{
					uint32 x = (px + x0) % 2048, y = (py + y0) % 2048;
					auto v = static_cast<typename S::Unit>(F::Get(src.data(), from + i));
					if(ia.GetPixel(x, y) != v) ia.SetPixel(x, y, v), d = true;
					if(++px == w) px = 0, py++;
				}
				bool e = Upload<F>(b.data(), ptr, bw, x0, y0, w, rx, ry, src.data() + from * F::BITS / 8, n);
				if(d != e) dirtyBad++;
				if(px != rx || py != ry) bad++;
				from += n;
			}
		}
		if(memcmp(a.data(), b.data(), a.size())) { bad++; b = a; }
		uint32 unit = F::BITS == 32 ? 4 : 1, stride = (x0 + w + 7) / 8 * 8 * unit;
		std::fill(ref.begin(), ref.begin() + stride * (y0 + h), 0xAA), std::fill(out.begin(), out.begin() + stride * (y0 + h), 0xAA);
		for(uint32 y = y0; y < y0 + h; y++) for(uint32 x = x0; x < x0 + w; x++) { uint32 v = ia.GetPixel(x, y); memcpy(&ref[y * stride + x * unit], &v, unit); }
		Decode<F>(b.data(), ptr, bw, out.data(), stride, x0, y0, w, h);
		if(memcmp(ref.data(), out.data(), stride * (y0 + h))) decodeBad++;
		blocks += w >= F::BW && h >= F::BH;
	}
	printf("%-4s 4000 transfers (%d with whole blocks): %d wrong writes, %d wrong dirty flags, %d wrong decodes\n", name, blocks, bad, dirtyBad, decodeBad);
	return bad + dirtyBad + decodeBad;
}
int main() { int r = Run<T8>("T8") + Run<T4>("T4") + Run<C32>("CT32"); return r != 0; }
