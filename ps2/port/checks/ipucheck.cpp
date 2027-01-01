// The NEON versions of upstream/Play-vita/Source/ee/IpuFast.h against the plain ones of Play!
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../../../upstream/Play-vita/Source/ee/IpuFast.h"
#include "idct/IEEE1180.h"
#include "mpeg2/InverseScanTable.h"

static uint32 g_seed = 1;
static uint32 Rand() { g_seed ^= g_seed << 13, g_seed ^= g_seed >> 17, g_seed ^= g_seed << 5; return g_seed; }

static void Plain(int16* p, bool intra, int16 scale, int16 dcMult, const uint8* iq, bool zigzag)
{
	for(int i = 0; i < 64; i++)
	{
		if(intra && i == 0) { p[0] = dcMult * p[0]; continue; }
		int16 sign = p[i] == 0 ? 0 : p[i] > 0 ? 1 : -1;
		p[i] = intra ? (p[i] * static_cast<int16>(iq[i]) * scale * 2) / 32 : (((p[i] * 2) + sign) * static_cast<int16>(iq[i]) * scale) / 32;
		if(sign && !(p[i] & 1)) p[i] = (p[i] - sign) | 1;
	}
	for(int i = 0; i < 64; i++) p[i] = std::min<int16>(std::max<int16>(p[i], -2048), 2047);
	int16 t[64];
	memcpy(t, p, 128);
	auto table = zigzag ? MPEG2::CInverseScanTable::m_nTable0 : MPEG2::CInverseScanTable::m_nTable1;
	for(int i = 0; i < 64; i++) p[i] = t[table[i]];
}

int main()
{
	const int N = 2000000;
	uint8 inverse[2][64];
	for(int i = 0; i < 64; i++) inverse[1][MPEG2::CInverseScanTable::m_nTable0[i]] = i, inverse[0][MPEG2::CInverseScanTable::m_nTable1[i]] = i;
	long badQuant = 0, off1 = 0, off2 = 0, shown = 0, blocks = 0;
	for(int n = 0; n < N; n++)
	{
		int16 a[64] = {}, b[64], c[64];
		uint8 iq[64];
		int count = 1 + Rand() % 64;
		if(n & 1) count = 1 + Rand() % 8;
		for(int i = 0; i < count; i++) a[i] = Rand() % 3 ? (Rand() % 5 ? int(Rand() % 31) - 15 : int(Rand() % 4095) - 2047) : 0;
		a[0] = Rand() % 2048;
		for(auto& q : iq) q = 1 + Rand() % 255;
		bool intra = Rand() & 1, zigzag = Rand() & 1;
		int16 scale = 1 + Rand() % 112, mult = 1 << (1 + Rand() % 3);
		memcpy(b, a, 128);
		Plain(a, intra, scale, mult, iq, zigzag);
		IpuFast::Dequantise(b, count, intra, scale, mult, iq, inverse[zigzag]);
		if(memcmp(a, b, 128)) badQuant++;
		if(n % 8) continue;
		blocks++;
		IDCT::CIEEE1180::GetInstance()->Transform(a, c);
		IpuFast::Transform(b);
		for(int i = 0; i < 64; i++)
		{
			int d = abs(c[i] - b[i]);
			if(d == 1) off1++;
			if(d > 1) { off2++; if(shown++ < 5) printf("block %d pixel %d: %d want %d\n", n, i, b[i], c[i]); }
		}
	}
	printf("dequantisation: %ld of %d blocks differ\ntransform: %ld blocks, pixels off by one %ld, by more %ld\n", badQuant, N, blocks, off1, off2);
	long off[4] = {}, worst = 0;
	for(int n = 0; n < 65536 / 64 * 8; n++)
	{
		uint8 m[0x180];
		uint32 got[256];
		for(auto& v : m) v = Rand();
		for(int i = 0; i < 64; i++) m[0x100 + i] = (n * 64 + i) & 255, m[0x140 + i] = ((n * 64 + i) >> 8) & 255; // every Cb, Cr
		uint32 th0 = n & 1 ? Rand() & 0x1FF : 0, th1 = n & 2 ? Rand() & 0x1FF : 0;
		IpuFast::ConvertColors(m, got, th0, th1);
		uint16 got16[256];
		IpuFast::ConvertPixels16(got, got16, 256);
		for(int i = 0; i < 256; i++)
		{
			float y = m[i], cb = m[0x100 + (i / 32) * 8 + (i % 16) / 2], cr = m[0x140 + (i / 32) * 8 + (i % 16) / 2];
			uint8 r = std::clamp(y + 1.402f * (cr - 128), 0.f, 255.f), g = std::clamp(y - 0.34414f * (cb - 128) - 0.71414f * (cr - 128), 0.f, 255.f), b = std::clamp(y + 1.772f * (cb - 128), 0.f, 255.f);
			uint8 a = r < th0 && g < th0 && b < th0 ? 0 : r < th1 && g < th1 && b < th1 ? 0x40 : 0x80;
			uint8 want[4] = {r, g, b, a}, have[4];
			memcpy(have, got + i, 4);
			for(int k = 0; k < 4; k++) if(want[k] != have[k]) off[k]++, worst = std::max<long>(worst, abs(want[k] - have[k]));
			uint32 q = got[i];
			uint16 w = ((q & 0xF8) >> 3) | ((q & 0xF800) >> 11) << 5 | ((q & 0xF80000) >> 19) << 10 | ((q & 0x80000000) >> 31) << 15;
			if(w != got16[i]) worst = 1000;
		}
	}
	printf("colours: of %d pixels, different R %ld, G %ld, B %ld, A %ld (by %ld at most)\n", 65536 / 64 * 8 * 256, off[0], off[1], off[2], off[3], worst);
}
