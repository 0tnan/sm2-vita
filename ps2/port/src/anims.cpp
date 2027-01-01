// The movements of the characters. The game keeps them packed (about 1 KB for 50 images) and opens them by blocks (5 to 20 KB) in a
// store of 180 KB, where the one used the longest ago makes room for the next. It is always full: when the characters around need a
// little more than that, each block goes just before it is needed again, and all of them are opened again for each image
// (4FED08, up to 150 ms of the EE for one image). Here the blocks that were opened stay in the memory of the Vita: the game still takes
// its place in its store, but what was there is copied instead of being worked out again, for the same time of the PS2.
// A block is only given back if all that it was made from is still the same, byte for byte.
#include "settings.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <unordered_map>
#include <vector>
#include <psp2/kernel/processmgr.h>

void HostLog(const char*, ...);
int g_hostAnims = 1;     // 0: never. 2: tests, opened again all the same, and compared. 3: tests, only what was opened without being interrupted is kept
unsigned char* g_hostEeSpr = nullptr;
int g_hostAnimsRoom = 0; // tests: KB of the game's own store (180), smaller: it runs out of room in any scene

namespace
{
	constexpr uint32_t RAM = 0x2000000, ROOM = 6 << 20;
	struct Range { uint32_t at, size; };
	struct Block
	{
		uint32_t clip, size, place, all; // place in the store: what it was made from, then what came out
		int32_t cost;
		Range from[7];
		uint32_t tests;            // only to compare: how many times,
		std::vector<uint8_t> seen; // and for each byte, the patterns found there (1: A5, 2: 5A). Both: nobody writes there
	};
	struct Pending { uint32_t clip, src, dest, size, sp, breaks; int32_t time; uint64_t since; bool on, known, filled; } g_open = {};
	std::unordered_map<uint32_t, Block> g_blocks; // by the address of the packed data
	std::deque<uint32_t> g_order;                 // in the order of their places, the oldest first
	std::unique_ptr<uint8_t[]> g_store;
	uint32_t g_next = 0;
	struct { uint32_t opened, copied, changed, notKept, different, usOpen, usCopy, mostOpen, elsewhere, holes, soon; } g_now = {};

	uint32_t Word(const uint8_t* ram, uint32_t a) { uint32_t v = 0; if(a <= RAM - 4) memcpy(&v, ram + a, 4); return v; }
	uint32_t Now() { return static_cast<uint32_t>(sceKernelGetProcessTimeWide()); }

	bool Same(const uint8_t* ram, const Block& b)
	{
		const uint8_t* p = g_store.get() + b.place;
		for(const auto& r : b.from)
		{
			if(memcmp(p, ram + r.at, r.size)) return false;
			p += r.size;
		}
		return true;
	}

	// room for so many bytes, all in one piece: the oldest blocks go
	uint32_t Take(uint32_t size)
	{
		const auto drop = [] { g_blocks.erase(g_order.front()), g_order.pop_front(); };
		if(g_next + size > ROOM)
		{
			while(!g_order.empty() && g_blocks[g_order.front()].place >= g_next) drop();
			g_next = 0;
		}
		while(!g_order.empty())
		{
			const Block& b = g_blocks[g_order.front()];
			if(b.place < g_next || b.place >= g_next + size) break;
			drop();
		}
		const uint32_t at = g_next;
		g_next += size;
		return at;
	}
}

// 4FED98: the game has taken a place in its store for a block. What it costs when it is there already, and it is copied; otherwise -1.
extern "C" int32_t ee_anim_find(uint8_t* ram, uint32_t clip, uint32_t src, uint32_t dest, uint32_t frames, uint32_t sp, int32_t time, uint32_t breaks)
{
	g_open.on = false;
	if(g_hostAnimsRoom) { const uint32_t kb = g_hostAnimsRoom * 1024, at = Word(ram, 0x60A8E8) + 4; if(at < RAM - 4) memcpy(ram + at, &kb, 4); }
	if(!g_hostAnims) return -1;
	const uint32_t size = frames * Word(ram, clip + 112);
	if(clip >= RAM - 256 || src >= RAM || !size || size > 0x40000 || dest >= RAM - size) return -1;
	const uint64_t since = sceKernelGetProcessTimeWide();
	bool known = false;
	if(const auto i = g_blocks.find(src); i != g_blocks.end())
	{
		const Block& b = i->second;
		known = b.clip == clip && b.size == size && Same(ram, b);
		if(!known) g_now.changed++;
		else if(g_hostAnims == 1)
		{
			memcpy(ram + dest, g_store.get() + b.place + b.all - size, size);
			g_now.copied++, g_now.usCopy += Now() - static_cast<uint32_t>(since);
			return b.cost;
		}
	}
	// A block is put together in the scratchpad (16 KB, when nobody else has it: 60A864), or in a place of its own (69B880). The game leaves
	// holes in it (the fourth number of some vectors): they keep what was there before. To find them, one pattern then the other
	bool filled = false;
	if(g_hostAnims == 2)
	{
		const int pattern = known && g_blocks[src].tests & 1 ? 0x5A : 0xA5;
		if(!Word(ram, clip + 72)) filled = true, memset(ram + dest, pattern, size); // opened in its place
		else if(Word(ram, 0x60A8F4) && !Word(ram, 0x60A864)) filled = true, memset(g_hostEeSpr, pattern, 0x4000);
		else g_now.elsewhere++;
	}
	g_open = {clip, src, dest, size, sp, breaks, time, since, true, known, filled};
	return -1;
}

// 4FF194: the block is open. Where the game stopped to read is still on its stack.
extern "C" void ee_anim_keep(const uint8_t* ram, uint32_t sp, int32_t time, uint32_t breaks)
{
	if(!g_open.on || g_open.sp != sp) return;
	const auto o = g_open;
	g_open.on = false;
	const uint32_t us = Now() - static_cast<uint32_t>(o.since);
	g_now.opened++, g_now.usOpen += us, g_now.mostOpen = std::max(g_now.mostOpen, us);
	if(o.known)
	{
		Block& b = g_blocks[o.src];
		const uint8_t *was = g_store.get() + b.place + b.all - o.size, *is = ram + o.dest;
		if(b.seen.empty()) b.seen.resize(o.size);
		if(o.filled)
			for(uint32_t i = 0, p = b.tests++ & 1; i < o.size; i++) b.seen[i] |= is[i] == (p ? 0x5A : 0xA5) ? p + 1 : 0;
		if(b.tests < 2) g_now.soon++;
		else if(memcmp(was, is, o.size))
		{
			uint32_t n = 0, first = o.size;
			for(uint32_t i = 0; i < o.size; i++) if(was[i] != is[i] && b.seen[i] != 3) n++, first = std::min(first, i);
			if(!n) g_now.holes++;
			else if(++g_now.different <= 3) HostLog("[MOVES] block %08X of %08X: %u bytes of %u are different, the first at %u (%u for an image)", o.src, o.clip, n, o.size, first, Word(ram, o.clip + 112));
		}
		g_now.copied++;
		return;
	}
	const bool direct = !Word(ram, o.clip + 72); // without steps: the two ways of 4FED08 have their own variables
	const uint32_t skeleton = Word(ram, o.clip + 48), usual = Word(ram, skeleton + 200), base = Word(ram, o.clip + 92);
	const uint32_t usualEnd = direct ? Word(ram, sp + 44) : std::max(Word(ram, sp + 16), Word(ram, sp + 32));
	const uint32_t baseEnd = direct ? Word(ram, sp + 48) : std::max(Word(ram, sp + 20), Word(ram, sp + 36));
	const uint32_t srcEnd = Word(ram, sp + 28), tracks = Word(ram, skeleton + 136);
	// clip + 60, left out: how many characters use it, that changes all the time
	Block b = {o.clip, o.size, 0, 0, o.time - time,
	           {{o.clip + 8, 52}, {o.clip + 64, 56}, {o.clip + 128, baseEnd - (o.clip + 128)}, {skeleton + 132, 72}, {Word(ram, skeleton + 140), tracks * 48}, {usual, usualEnd - usual}, {o.src, srcEnd - o.src}}};
	bool good = (o.breaks == breaks || g_hostAnims != 3) && b.cost >= 0 && base >= o.clip + 128 && base <= baseEnd && tracks <= 64;
	uint32_t from = 0;
	for(const auto& r : b.from) good = good && r.size <= 0x8000 && r.at < RAM - 0x8000, from += r.size;
	if(!good) { g_now.notKept++; return; }
	if(!g_store) g_store.reset(new uint8_t[ROOM]);
	if(const auto i = g_blocks.find(o.src); i != g_blocks.end()) g_order.erase(std::find(g_order.begin(), g_order.end(), o.src)), g_blocks.erase(i);
	b.all = from + b.size;
	b.place = Take((b.all + 63) & ~63);
	uint8_t* p = g_store.get() + b.place;
	for(const auto& r : b.from) memcpy(p, ram + r.at, r.size), p += r.size;
	memcpy(p, ram + o.dest, b.size);
	g_blocks[o.src] = b, g_order.push_back(o.src);
}

void AnimsLog()
{
	const auto s = g_now;
	g_now = {};
	if(s.opened || s.copied)
		HostLog("[MOVES] blocks opened by the game: %u, %.2f ms each, %.2f ms at most | copied: %u, %.3f ms each | %u had changed, %u not kept, %u different, %u but for holes, %u not by the scratchpad, %u too soon to tell | %u in the store", s.opened, s.opened ? s.usOpen / 1000.0 / s.opened : 0.0, s.mostOpen / 1000.0,
		        s.copied, s.copied ? s.usCopy / 1000.0 / s.copied : 0.0, s.changed, s.notKept, s.different, s.holes, s.elsewhere, s.soon, static_cast<unsigned>(g_blocks.size()));
}
