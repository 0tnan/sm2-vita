// GS memory layouts by whole blocks (256 bytes), in NEON: what the game uploads
// and what the renderer decodes, instead of Play!'s pixel by pixel accesses.
// Same results as CGsPixelFormats::CPixelIndexor (swizzlecheck.cpp).
#pragma once
#include <arm_neon.h>
#include <algorithm>
#include <cstring>
#include "gs/GsPixelFormats.h"

namespace GsSwizzle
{
	// slots of the 8 words of a column's even rows (W) and odd rows (V):
	// 0 1 4 5 8 9 12 13 / 2 3 6 7 10 11 14 15, for PSMCT32, PSMT8 and PSMT4
	struct COLUMN { uint32x4_t w[2], v[2]; };
	static inline uint32x4_t Lo(uint32x4_t a, uint32x4_t b) { return vcombine_u32(vget_low_u32(a), vget_low_u32(b)); }
	static inline uint32x4_t Hi(uint32x4_t a, uint32x4_t b) { return vcombine_u32(vget_high_u32(a), vget_high_u32(b)); }

	static inline uint32x4_t PutColumn(uint8* dst, const COLUMN& c, uint32x4_t diff)
	{
		auto p = reinterpret_cast<uint32*>(dst);
		uint32x4_t n[4] = {Lo(c.w[0], c.v[0]), Hi(c.w[0], c.v[0]), Lo(c.w[1], c.v[1]), Hi(c.w[1], c.v[1])};
		for(int i = 0; i < 4; i++)
		{
			diff = vorrq_u32(diff, veorq_u32(vld1q_u32(p + i * 4), n[i]));
			vst1q_u32(p + i * 4, n[i]);
		}
		return diff;
	}
	static inline COLUMN GetColumn(const uint8* src)
	{
		auto p = reinterpret_cast<const uint32*>(src);
		uint32x4_t q[4] = {vld1q_u32(p), vld1q_u32(p + 4), vld1q_u32(p + 8), vld1q_u32(p + 12)};
		return {{Lo(q[0], q[1]), Lo(q[2], q[3])}, {Hi(q[0], q[1]), Hi(q[2], q[3])}};
	}

	struct T8
	{
		typedef CGsPixelFormats::STORAGEPSMT8 Storage;
		enum { BW = 16, BH = 16, BITS = 8 };
		static uint32 Get(const uint8* s, uint32 i) { return s[i]; }
		static uint8x16_t Swap(uint8x16_t v) { return vreinterpretq_u8_u32(vrev64q_u32(vreinterpretq_u32_u8(v))); }
		static inline void Words(uint8x16_t a, uint8x16_t c, uint32x4_t* out)
		{
			auto z = vzipq_u8(a, c);
			auto w = vzipq_u16(vreinterpretq_u16_u8(z.val[0]), vreinterpretq_u16_u8(z.val[1]));
			out[0] = vreinterpretq_u32_u16(w.val[0]), out[1] = vreinterpretq_u32_u16(w.val[1]);
		}
		static inline void Rows(const uint32x4_t* w, uint8x16_t& a, uint8x16_t& c)
		{
			auto z = vuzpq_u16(vreinterpretq_u16_u32(w[0]), vreinterpretq_u16_u32(w[1]));
			auto r = vuzpq_u8(vreinterpretq_u8_u16(z.val[0]), vreinterpretq_u8_u16(z.val[1]));
			a = r.val[0], c = r.val[1];
		}
		static uint32x4_t Write(uint8* dst, const uint8* src, uint32 pitch, uint32x4_t diff)
		{
			for(int k = 0; k < 4; k++, dst += 64, src += pitch * 4)
			{
				uint8x16_t r[4] = {vld1q_u8(src), vld1q_u8(src + pitch), vld1q_u8(src + pitch * 2), vld1q_u8(src + pitch * 3)};
				int s = k & 1 ? 0 : 2;
				r[s] = Swap(r[s]), r[s + 1] = Swap(r[s + 1]);
				COLUMN c;
				Words(r[0], r[2], c.w);
				Words(r[1], r[3], c.v);
				diff = PutColumn(dst, c, diff);
			}
			return diff;
		}
		static void Read(const uint8* src, uint8* dst, uint32 pitch)
		{
			for(int k = 0; k < 4; k++, src += 64, dst += pitch * 4)
			{
				COLUMN c = GetColumn(src);
				uint8x16_t r[4];
				Rows(c.w, r[0], r[2]);
				Rows(c.v, r[1], r[3]);
				int s = k & 1 ? 0 : 2;
				r[s] = Swap(r[s]), r[s + 1] = Swap(r[s + 1]);
				for(int i = 0; i < 4; i++) vst1q_u8(dst + pitch * i, r[i]);
			}
		}
	};

	struct T4
	{
		typedef CGsPixelFormats::STORAGEPSMT4 Storage;
		enum { BW = 32, BH = 16, BITS = 4 };
		static uint32 Get(const uint8* s, uint32 i) { return s[i / 2] >> (i & 1) * 4 & 15; }
		static uint8x16_t Swap(uint8x16_t v) { return vreinterpretq_u8_u16(vrev32q_u16(vreinterpretq_u16_u8(v))); }
		static inline void Words(uint8x16_t a, uint8x16_t c, uint32x4_t* out)
		{
			auto b = vzipq_u8(vsliq_n_u8(a, c, 4), vsriq_n_u8(c, a, 4)); // even pixels, odd pixels: a in the low halves, c in the high ones
			auto l = vzip_u8(vget_low_u8(b.val[0]), vget_high_u8(b.val[0])), h = vzip_u8(vget_low_u8(b.val[1]), vget_high_u8(b.val[1]));
			auto w = vzipq_u16(vreinterpretq_u16_u8(vcombine_u8(l.val[0], l.val[1])), vreinterpretq_u16_u8(vcombine_u8(h.val[0], h.val[1])));
			out[0] = vreinterpretq_u32_u16(w.val[0]), out[1] = vreinterpretq_u32_u16(w.val[1]);
		}
		static uint32x4_t Write(uint8* dst, const uint8* src, uint32 pitch, uint32x4_t diff)
		{
			for(int k = 0; k < 4; k++, dst += 64, src += pitch * 4)
			{
				uint8x16_t r[4] = {vld1q_u8(src), vld1q_u8(src + pitch), vld1q_u8(src + pitch * 2), vld1q_u8(src + pitch * 3)};
				int s = k & 1 ? 0 : 2;
				r[s] = Swap(r[s]), r[s + 1] = Swap(r[s + 1]);
				COLUMN c;
				Words(r[0], r[2], c.w);
				Words(r[1], r[3], c.v);
				diff = PutColumn(dst, c, diff);
			}
			return diff;
		}
		// words -> the 32 pixels of a row in the low halves (a) and of another in the high ones (c), one byte each
		static inline void Rows(const uint32x4_t* w, bool swapA, uint8* a, uint8* c)
		{
			auto z = vuzpq_u16(vreinterpretq_u16_u32(w[0]), vreinterpretq_u16_u32(w[1]));
			auto l = vuzpq_u8(vreinterpretq_u8_u16(z.val[0]), vreinterpretq_u8_u16(z.val[0])), h = vuzpq_u8(vreinterpretq_u8_u16(z.val[1]), vreinterpretq_u8_u16(z.val[1]));
			uint8x16_t b0 = vcombine_u8(vget_low_u8(l.val[0]), vget_low_u8(l.val[1])), b1 = vcombine_u8(vget_low_u8(h.val[0]), vget_low_u8(h.val[1]));
			const uint8x16_t low = vdupq_n_u8(15);
			uint8x16_t a0 = vandq_u8(b0, low), a1 = vandq_u8(b1, low), c0 = vshrq_n_u8(b0, 4), c1 = vshrq_n_u8(b1, 4);
			if(swapA) a0 = T8::Swap(a0), a1 = T8::Swap(a1);
			else c0 = T8::Swap(c0), c1 = T8::Swap(c1);
			vst1q_u8(a, a0), vst1q_u8(a + 16, a1), vst1q_u8(c, c0), vst1q_u8(c + 16, c1);
		}
		static void Read(const uint8* src, uint8* dst, uint32 pitch)
		{
			for(int k = 0; k < 4; k++, src += 64, dst += pitch * 4)
			{
				COLUMN c = GetColumn(src);
				Rows(c.w, k & 1, dst, dst + pitch * 2);
				Rows(c.v, k & 1, dst + pitch, dst + pitch * 3);
			}
		}
	};

	struct C32
	{
		typedef CGsPixelFormats::STORAGEPSMCT32 Storage;
		enum { BW = 8, BH = 8, BITS = 32 };
		static uint32 Get(const uint8* s, uint32 i) { uint32 v; memcpy(&v, s + i * 4, 4); return v; }
		// The same, and asks for the block that comes next: 16 lines of memory for each block, a third of the time when they are
		// asked ahead (NOTES.md, [HOST] memory). An address that means nothing does no harm.
		static uint32x4_t WriteAhead(uint8* dst, const uint8* src, uint32 pitch, uint32x4_t diff, const uint8* nextDst, const uint8* nextSrc)
		{
			for(int k = 0; k < 4; k++, dst += 64, src += pitch * 2, nextDst += 64, nextSrc += pitch * 2)
			{
				__builtin_prefetch(nextSrc), __builtin_prefetch(nextSrc + pitch);
				__builtin_prefetch(nextDst), __builtin_prefetch(nextDst + 32);
				auto a = reinterpret_cast<const uint32*>(src), b = reinterpret_cast<const uint32*>(src + pitch);
				diff = PutColumn(dst, {{vld1q_u32(a), vld1q_u32(a + 4)}, {vld1q_u32(b), vld1q_u32(b + 4)}}, diff);
			}
			return diff;
		}
		static uint32x4_t Write(uint8* dst, const uint8* src, uint32 pitch, uint32x4_t diff)
		{
			for(int k = 0; k < 4; k++, dst += 64, src += pitch * 2)
			{
				auto a = reinterpret_cast<const uint32*>(src), b = reinterpret_cast<const uint32*>(src + pitch);
				diff = PutColumn(dst, {{vld1q_u32(a), vld1q_u32(a + 4)}, {vld1q_u32(b), vld1q_u32(b + 4)}}, diff);
			}
			return diff;
		}
		static void Read(const uint8* src, uint8* dst, uint32 pitch)
		{
			for(int k = 0; k < 4; k++, src += 64, dst += pitch * 2)
			{
				COLUMN c = GetColumn(src);
				auto a = reinterpret_cast<uint32*>(dst), b = reinterpret_cast<uint32*>(dst + pitch);
				vst1q_u32(a, c.w[0]), vst1q_u32(a + 4, c.w[1]), vst1q_u32(b, c.v[0]), vst1q_u32(b + 4, c.v[1]);
			}
		}
	};

	static const uint32 MASK = CGSHandler::RAMSIZE - 1;

	// address of the page of pixel (x, y), before the wrap at the end of the memory
	template <typename F>
	static inline uint32 Page(uint32 ptr, uint32 bw, uint32 x, uint32 y)
	{
		typedef typename F::Storage S;
		return ptr + (x / S::PAGEWIDTH + (y / S::PAGEHEIGHT) * (bw * 64) / S::PAGEWIDTH) * CGsPixelFormats::PAGESIZE;
	}
	// offsets in the page of the pixels of row y (in half bytes for PSMT4)
	template <typename F>
	static inline const uint32* Row(uint32 y)
	{
		typedef typename F::Storage S;
		static const uint32* table = CGsPixelFormats::CPixelIndexor<S>::GetPageOffsets();
		return table + (y % S::PAGEHEIGHT) * S::PAGEWIDTH;
	}
	template <typename F>
	static inline uint32 BlockAddress(uint32 ptr, uint32 bw, uint32 x, uint32 y)
	{
		typedef typename F::Storage S;
		return (Page<F>(ptr, bw, x, y) + S::m_nBlockSwizzleTable[y % S::PAGEHEIGHT / F::BH][x % S::PAGEWIDTH / F::BW] * 256) & MASK;
	}

	// n pixels of a row, taken from pixel 'from' of src; true if one changed
	template <typename F>
	static bool WriteRow(uint8* ram, uint32 ptr, uint32 bw, uint32 x, uint32 y, uint32 n, const uint8* src, uint32 from)
	{
		typedef typename F::Storage S;
		const uint32* row = Row<F>(y);
		uint32 diff = 0;
		while(n)
		{
			uint32 page = Page<F>(ptr, bw, x, y), in = x % S::PAGEWIDTH, k = std::min<uint32>(n, S::PAGEWIDTH - in);
			for(uint32 i = 0; i < k; i++)
			{
				uint32 o = row[in + i], v = F::Get(src, from + i);
				if constexpr(F::BITS == 4)
				{
					uint8* p = ram + ((page + (o >> 1)) & MASK);
					uint32 old = *p, now = o & 1 ? (old & 0x0F) | v << 4 : (old & 0xF0) | v;
					diff |= old ^ now;
					*p = now;
				}
				else
				{
					auto p = reinterpret_cast<typename S::Unit*>(ram + ((page + o) & MASK));
					diff |= *p ^ v;
					*p = v;
				}
			}
			x += k, from += k, n -= k;
		}
		return diff != 0;
	}

	// count pixels of a transfer w pixels wide to (x0, y0), of which 'rx, ry' is the next one
	template <typename F>
	static bool Upload(uint8* ram, uint32 ptr, uint32 bw, uint32 x0, uint32 y0, uint32 w, uint32& rx, uint32& ry, const uint8* src, uint32 count)
	{
		uint32x4_t diff = vdupq_n_u32(0);
		bool changed = false;
		const bool blocks = !(x0 % F::BW) && !(w % F::BW);
		const uint32 pitch = w * F::BITS / 8, step = F::BW * F::BITS / 8;
		uint32 from = 0;
		while(from < count)
		{
			uint32 y = (ry + y0) % 2048;
			if(blocks && !rx && !(y % F::BH) && count - from >= w * F::BH)
			{
				const uint8* s = src + static_cast<uint64>(from) * F::BITS / 8;
				for(uint32 x = 0; x < w; x += F::BW, s += step) diff = F::Write(ram + BlockAddress<F>(ptr, bw, x0 + x, y), s, pitch, diff);
				ry += F::BH;
				from += w * F::BH;
				continue;
			}
			uint32 n = std::min(count - from, w - rx);
			changed |= WriteRow<F>(ram, ptr, bw, x0 + rx, y, n, src, from);
			from += n;
			rx += n;
			if(rx == w) rx = 0, ry++;
		}
		uint32x2_t d = vorr_u32(vget_low_u32(diff), vget_high_u32(diff));
		return changed | ((vget_lane_u32(d, 0) | vget_lane_u32(d, 1)) != 0);
	}

	static inline bool Changed(uint32x4_t diff)
	{
		uint32x2_t d = vorr_u32(vget_low_u32(diff), vget_high_u32(diff));
		return (vget_lane_u32(d, 0) | vget_lane_u32(d, 1)) != 0;
	}

	// 16x16 pixels of 32 bits at (x, y), multiples of 8; after them, probably those at (nextX, nextY), from nextSrc. True if one changed
	static bool UploadSquare(uint8* ram, uint32 ptr, uint32 bw, uint32 x, uint32 y, const uint8* src, uint32 nextX, uint32 nextY, const uint8* nextSrc)
	{
		uint8* const to[5] = {ram + BlockAddress<C32>(ptr, bw, x, y), ram + BlockAddress<C32>(ptr, bw, x + 8, y), ram + BlockAddress<C32>(ptr, bw, x, y + 8),
		                      ram + BlockAddress<C32>(ptr, bw, x + 8, y + 8), ram + BlockAddress<C32>(ptr, bw, nextX % 2048, nextY % 2048)};
		const uint8* const from[5] = {src, src + 32, src + 512, src + 544, nextSrc};
		uint32x4_t diff = vdupq_n_u32(0);
		for(int i = 0; i < 4; i++) diff = C32::WriteAhead(to[i], from[i], 64, diff, to[i + 1], from[i + 1]);
		return Changed(diff);
	}

	// pixels (x0, y0) + (w, h) to dst (the pixel 0, 0): one byte each (PSMT8, PSMT4) or four
	template <typename F>
	static void Decode(const uint8* ram, uint32 ptr, uint32 bw, uint8* dst, uint32 stride, uint32 x0, uint32 y0, uint32 w, uint32 h)
	{
		typedef typename F::Storage S;
		const uint32 unit = F::BITS == 32 ? 4 : 1;
		for(uint32 y = y0; y < y0 + h;)
		{
			uint32 x = x0;
			const bool whole = !(y % F::BH) && y0 + h - y >= F::BH && !(x0 % F::BW);
			const uint32 rows = whole ? static_cast<uint32>(F::BH) : 1;
			if(whole)
				for(auto from = ram + BlockAddress<F>(ptr, bw, x, y); x0 + w - x >= F::BW; x += F::BW)
				{
					// the next one is asked for ahead: see C32::WriteAhead
					const uint32 nextX = x0 + w - x >= 2 * F::BW ? x + F::BW : x0, nextY = nextX == x0 ? y + F::BH : y;
					const auto next = ram + BlockAddress<F>(ptr, bw, nextX, nextY);
					for(int i = 0; i < 256; i += 32) __builtin_prefetch(next + i);
					F::Read(from, dst + y * stride + x * unit, stride);
					from = nextY == y ? next : from;
				}
			for(uint32 r = y; r < y + rows && x < x0 + w; r++)
			{
				const uint32* row = Row<F>(r);
				for(uint32 i = x; i < x0 + w; i++)
				{
					uint32 page = Page<F>(ptr, bw, i, r), o = row[i % S::PAGEWIDTH];
					if constexpr(F::BITS == 4) dst[r * stride + i] = ram[(page + (o >> 1)) & MASK] >> (o & 1) * 4 & 15;
					else if constexpr(F::BITS == 8) dst[r * stride + i] = ram[(page + o) & MASK];
					else memcpy(dst + r * stride + i * 4, ram + ((page + o) & MASK), 4);
				}
			}
			y += rows;
		}
	}
}
