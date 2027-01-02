#include "disc_stream.h"
#include <psp2/io/fcntl.h>
#include <psp2/kernel/processmgr.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <stdexcept>
#include <string>
#include <thread>
#include "gxm_core.h"
#include "languages.h"
#include "Sm2Probe.h"
#include "Sleeper.h"

int g_hostReadAhead = 1; // option lecture. 0: only for tests; 2: as up to 0.49, what follows is read ahead but not what the game has just asked for

DISC_STATS g_discStats;
static uint64 s_left = 0; // less than one KB, not yet in g_hostAsked
static std::string s_other;
static std::vector<DISC_PIECE> s_pieces;
void DiscPieces(const char* other, std::vector<DISC_PIECE> pieces) { s_other = other, s_pieces = std::move(pieces); }
extern void (*g_hostDiscSoon)(uint32 sector, uint32 count); // Iop_Cdvdman.cpp

class CDiscStream : public Framework::CStream
{
public:
	CDiscStream(const char* path)
	{
		m_file = sceIoOpen(path, SCE_O_RDONLY, 0);
		if(m_file < 0)
		{
			HostLog("[DISC] %s: %08X", path, m_file);
			throw std::runtime_error("disc image: cannot open");
		}
		m_size = sceIoLseek(m_file, 0, SCE_SEEK_END);
		if(!s_pieces.empty()) m_other = sceIoOpen(s_other.c_str(), SCE_O_RDONLY, 0), m_pieces = s_pieces;
		if(m_other < 0 && !m_pieces.empty()) HostLog("[DISC] %s: %08X", s_other.c_str(), m_other), m_pieces.clear();
		for(auto& b : m_buffers) b.data = std::make_unique<uint8[]>(BUFFER);
		m_worker = std::thread([this]() { Work(); });
		HostLog("[DISC] %s: %llu bytes", path, static_cast<unsigned long long>(m_size));
		if(g_hostReadAhead != 1) return;
		s_last = this;
		g_hostDiscSoon = [](uint32 sector, uint32 count) { s_last->Soon(static_cast<uint64>(sector) * BLOCK, static_cast<uint64>(count) * BLOCK); };
	}

	~CDiscStream() override
	{
		if(s_last == this) g_hostDiscSoon = nullptr, s_last = nullptr;
		m_stop = true;
		m_work.Wake();
		m_worker.join();
		sceIoClose(m_file);
		if(m_other >= 0) sceIoClose(m_other);
	}

	void Seek(int64 position, Framework::STREAM_SEEK_DIRECTION whence) override
	{
		if(whence == Framework::STREAM_SEEK_CUR) position += m_position;
		else if(whence == Framework::STREAM_SEEK_END) position += m_size;
		m_position = position < 0 ? 0 : position;
		m_eof = false;
	}

	uint64 Tell() override { return m_position; }
	bool IsEOF() override { return m_eof; }
	uint64 Write(const void*, uint64) override { throw std::runtime_error("disc image: read only"); }

	uint64 Read(void* out, uint64 length) override
	{
		auto dst = static_cast<uint8*>(out);
		uint64 done = 0;
		while(done < length)
		{
			auto b = Find(m_position);
			if(!b)
			{
				b = WaitComing(m_position);
				if(!b) b = Load(m_position);
				if(!b)
				{
					m_eof = true;
					break;
				}
			}
			uint64 n = std::min<uint64>(length - done, b->start + b->filled - m_position);
			memcpy(dst + done, b->data.get() + (m_position - b->start), n);
			b->lastUse = ++m_uses;
			if(b->follows) ReadAhead(*b);
			done += n;
			m_position += n;
		}
		g_discStats.asked += done;
		s_left += done;
		g_hostAsked += s_left / 1024;
		s_left %= 1024;
		return done;
	}

	// The game has just asked for this and gets it a little later (200 us for each sector): it is read meanwhile, no more than that
	void Soon(uint64 start, uint64 length)
	{
		const uint64 end = std::min(start + length, m_size);
		for(int given = 0; start < end && given < MOST_SOON;)
		{
			auto b = Find(start);
			if(!b) b = FindComing(start);
			if(!b)
			{
				b = Give(start, std::min<uint64>(end - start, BUFFER), start != 0 && (Find(start - 1) || FindComing(start - 1)));
				if(!b) return;
				g_discStats.soon++;
				given++;
			}
			b->lastUse = ++m_uses;
			start = b->start + b->wanted;
		}
	}

private:
	enum
	{
		BLOCK = 2048,
		BUFFER = 128 * 1024,
		BUFFERS = 8, // the game reads several files at once (picture, sound, city)
		MOST_SOON = 5,
	};
	struct BUFFERED
	{
		std::unique_ptr<uint8[]> data;
		uint64 start = 0, wanted = 0, filled = 0;
		uint32 lastUse = 0;
		bool follows = false; // comes after another one: the game is reading a file, and will want the next
		std::atomic<bool> busy{false}; // it belongs to the other thread until it has filled it
	};

	BUFFERED* Find(uint64 position)
	{
		for(auto& b : m_buffers)
		{
			if(!b.busy && position >= b.start && position < b.start + b.filled) return &b;
		}
		return nullptr;
	}

	BUFFERED* FindComing(uint64 position)
	{
		for(auto& b : m_buffers)
		{
			if(b.busy && position >= b.start && position < b.start + b.wanted) return &b;
		}
		return nullptr;
	}

	BUFFERED* WaitComing(uint64 position)
	{
		auto b = FindComing(position);
		if(!b) return Find(position); // it may have come since
		uint64 before = sceKernelGetProcessTimeWide();
		while(b->busy) m_end.Wait(); // the sign may be the one of another buffer
		uint32 time = static_cast<uint32>(sceKernelGetProcessTimeWide() - before);
		g_discStats.time += time;
		g_discStats.longest = std::max<uint32>(g_discStats.longest, time);
		return Find(position);
	}

	void ReadAhead(BUFFERED& b)
	{
		if(!g_hostReadAhead || std::any_of(m_buffers, m_buffers + BUFFERS, [](const BUFFERED& o) { return o.busy.load(); })) return;
		uint64 next = b.start + b.filled;
		if(b.filled != b.wanted || next >= m_size || Find(next)) return;
		b.follows = false; // once is enough
		if(Give(next, BUFFER, true, &b)) g_discStats.ahead++;
	}

	// To the other thread
	BUFFERED* Give(uint64 start, uint64 length, bool follows, const BUFFERED* keep = nullptr)
	{
		auto b = Oldest(keep);
		if(!b) return nullptr;
		b->start = start;
		b->wanted = length;
		b->filled = 0;
		b->follows = follows;
		b->lastUse = m_uses;
		b->busy = true;
		// as many places as buffers, and a buffer is only there once: the place is free
		uint32 n = m_given.load();
		m_queue[n % BUFFERS] = b;
		m_given.store(n + 1);
		m_work.Wake();
		return b;
	}

	void Work()
	{
		// it hardly does anything but wait for the memory card
		sceKernelChangeThreadPriority(sceKernelGetThreadId(), 0x50);
		for(uint32 next = 0;;)
		{
			while(next == m_given.load())
			{
				if(m_stop) return;
				m_work.Wait();
			}
			auto& b = *m_queue[next++ % BUFFERS];
			Fill(b);
			b.busy = false;
			m_end.Wake();
		}
	}

	BUFFERED* Oldest(const BUFFERED* keep)
	{
		BUFFERED* oldest = nullptr;
		for(auto& b : m_buffers)
		{
			if(&b != keep && !b.busy && (!oldest || b.lastUse < oldest->lastUse)) oldest = &b;
		}
		return oldest;
	}

	int Fill(BUFFERED& b)
	{
		int n = 0;
		uint32 done = 0;
		while(done < b.wanted)
		{
			// nearly always the disc itself, in one go
			SceUID file = m_file;
			uint64 at = b.start + done, length = b.wanted - done;
			for(auto& p : m_pieces)
			{
				if(p.start + p.length <= at) continue;
				if(p.start > at) length = std::min<uint64>(length, p.start - at);
				else length = std::min<uint64>(length, p.start + p.length - at), at = at - p.start + p.at, file = p.other ? m_other : m_file;
				break;
			}
			n = sceIoPread(file, b.data.get() + done, length, at);
			if(n < 0) HostLog("[DISC] read at %llu (%s): %08X", static_cast<unsigned long long>(at), file == m_file ? "disc" : "voices", n);
			if(n <= 0) break;
			if(file != m_file) g_discStats.voices += n;
			done += n;
			if(static_cast<uint64>(n) < length) break; // the end of the disc
		}
		b.filled = done;
		return done ? done : n;
	}

	BUFFERED* Load(uint64 position)
	{
		BUFFERED* b;
		while(!(b = Oldest(nullptr))) m_end.Wait(); // all of them with the other thread
		b->start = position & ~static_cast<uint64>(BLOCK - 1);
		b->wanted = BUFFER;
		b->filled = 0;
		b->follows = (b->start != 0) && Find(b->start - 1);
		uint64 before = sceKernelGetProcessTimeWide();
		int n = Fill(*b);
		uint32 time = static_cast<uint32>(sceKernelGetProcessTimeWide() - before);
		if(n <= 0 || b->start + n <= position) return nullptr;
		g_discStats.reads++;
		g_discStats.bytes += n;
		g_discStats.time += time;
		g_discStats.longest = std::max<uint32>(g_discStats.longest, time);
		return b;
	}

	static inline CDiscStream* s_last = nullptr;
	SceUID m_file = -1, m_other = -1;
	std::vector<DISC_PIECE> m_pieces; // in order
	uint64 m_size = 0, m_position = 0;
	uint32 m_uses = 0;
	bool m_eof = false;
	BUFFERED m_buffers[BUFFERS];
	BUFFERED* m_queue[BUFFERS] = {};
	std::atomic<uint32> m_given{0};
	std::atomic<bool> m_stop{false};
	CSleeper m_work, m_end;
	std::thread m_worker;
};

std::unique_ptr<Framework::CStream> OpenDiscStream(const char* path)
{
	return std::make_unique<CDiscStream>(path);
}
