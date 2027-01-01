// Decoded textures, by TEX0. Same service as Play!'s CGsTextureCache, with what
// is looked at for every draw and every upload in small arrays, without holes.
#pragma once
#include <algorithm>
#include <arm_neon.h>
#include "gs/GSHandler.h"
#include "gs/GsCachedArea.h"

template <typename HANDLE>
class CTextureCache
{
public:
	enum
	{
		COUNT = 256,
		PICTURES = 32, // without being used, before an entry goes
		RANGES = 4096, // about ten pictures
	};
	struct ENTRY
	{
		HANDLE handle;
		CGsCachedArea area;
	};

	ENTRY* Search(const CGSHandler::TEX0& tex0)
	{
		uint64 key = Key(tex0);
		uint32 low = static_cast<uint32>(key);
		if(m_last < m_count && m_low[m_last] == low && m_key[m_last] == key) return Use(m_last);
		for(uint32 i = 0; i < m_count; i++)
			if(m_low[i] == low && m_key[i] == key) return Use(i);
		return nullptr;
	}

	ENTRY* Insert(const CGSHandler::TEX0& tex0)
	{
		uint32 slot = m_count < COUNT ? m_count++ : std::min_element(m_stamp, m_stamp + COUNT) - m_stamp;
		// some games give no buffer width: it is the image's
		uint32 bufSize = tex0.GetBufWidth();
		if(!bufSize) bufSize = std::min<uint32>(tex0.GetWidth(), CGSHandler::TEX0_MAX_TEXTURE_SIZE);
		auto& e = m_entry[slot];
		e.handle = HANDLE();
		e.area.SetArea(tex0.nPsm, tex0.GetBufPtr(), bufSize, std::min<uint32>(tex0.GetHeight(), CGSHandler::TEX0_MAX_TEXTURE_SIZE));
		e.area.ClearDirtyPages();
		m_seen[slot] = m_ranges;
		m_key[slot] = Key(tex0);
		m_low[slot] = static_cast<uint32>(m_key[slot]);
		m_begin[slot] = tex0.GetBufPtr();
		m_end[slot] = m_begin[slot] + e.area.GetSize();
		return Use(slot);
	}

	// For each upload, hundreds of times per picture: only noted. An entry looks at what was noted since its last use when
	// it is used again, a few dozen times per picture.
	void InvalidateRange(uint32 start, uint32 size)
	{
		const uint32 i = m_ranges++ % RANGES;
		m_rangeLo[i] = start, m_rangeHi[i] = start + size;
	}

	// Those that have not been used for a while go: most textures never come here (see CGSH_Gxm::SetupContent).
	// Not while an entry is in use: the others move.
	void NextPicture()
	{
		const uint32 old = m_clockAt[m_picture % PICTURES];
		m_clockAt[m_picture++ % PICTURES] = m_clock;
		for(uint32 i = 0; i < m_count;)
		{
			if(m_stamp[i] > old || m_picture <= PICTURES) { i++; continue; }
			const uint32 end = --m_count;
			if(i != end)
			{
				m_entry[i] = std::move(m_entry[end]);
				m_key[i] = m_key[end], m_low[i] = m_low[end], m_begin[i] = m_begin[end], m_end[i] = m_end[end], m_stamp[i] = m_stamp[end], m_seen[i] = m_seen[end];
			}
			m_entry[end].handle = HANDLE();
			m_begin[end] = m_end[end] = 0;
		}
		m_last = 0;
	}

	void Flush()
	{
		for(uint32 i = 0; i < COUNT; i++)
		{
			m_entry[i].handle = HANDLE();
			m_entry[i].area.ClearDirtyPages();
			m_key[i] = ~0ULL, m_low[i] = ~0U, m_begin[i] = m_end[i] = m_stamp[i] = 0;
		}
		m_count = 0;
	}

	CTextureCache() { Flush(); }

private:
	// address, width, format and size: the rest does not change the texels
	static uint64 Key(const CGSHandler::TEX0& tex0) { return static_cast<uint64>(tex0) & ((1ULL << 34) - 1); }
	// what was written since the last use
	void Look(uint32 i)
	{
		const uint32 count = m_ranges - m_seen[i];
		if(!count) return;
		auto& area = m_entry[i].area;
		if(count > RANGES)
			area.Invalidate(0, CGSHandler::RAMSIZE);
		else
		{
			const uint32 begin = m_begin[i], end = m_end[i];
			const uint32x4_t begins = vdupq_n_u32(begin), ends = vdupq_n_u32(end);
			for(uint32 k = m_seen[i]; k != m_ranges;)
			{
				const uint32 at = k % RANGES;
				if(m_ranges - k >= 4 && at + 4 <= RANGES)
				{
					const uint32x4_t both = vandq_u32(vcltq_u32(begins, vld1q_u32(m_rangeHi + at)), vcltq_u32(vld1q_u32(m_rangeLo + at), ends));
					if(!vget_lane_u64(vreinterpret_u64_u16(vmovn_u32(both)), 0)) { k += 4; continue; }
				}
				if(begin < m_rangeHi[at] && m_rangeLo[at] < end) area.Invalidate(m_rangeLo[at], m_rangeHi[at] - m_rangeLo[at]);
				k++;
			}
		}
		m_seen[i] = m_ranges;
	}
	ENTRY* Use(uint32 i)
	{
		Look(i);
		m_last = i;
		m_stamp[i] = ++m_clock;
		return &m_entry[i];
	}

	uint32 m_low[COUNT], m_begin[COUNT], m_end[COUNT], m_stamp[COUNT];
	uint64 m_key[COUNT];
	uint32 m_count = 0, m_last = 0, m_clock = 0;
	uint32 m_seen[COUNT] = {}, m_ranges = 0; // what was noted, up to where each entry has looked
	uint32 m_rangeLo[RANGES], m_rangeHi[RANGES];
	uint32 m_clockAt[PICTURES] = {}, m_picture = 0;
	ENTRY m_entry[COUNT];
};
