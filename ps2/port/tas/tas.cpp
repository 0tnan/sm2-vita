// Who holds the memory of the heap (tests only, linked by tas/build.sh): each block is noted with the place that asked for it, and
// the places that hold the most are written in the log every 30 s, with what they gained since the first time. Read by tas/lire.py
#include <psp2/kernel/threadmgr.h>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <algorithm>

void HostLog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
extern "C" {
void* __real_malloc(size_t); void __real_free(void*); void* __real_calloc(size_t, size_t); void* __real_realloc(void*, size_t); void* __real_memalign(size_t, size_t);
}
namespace
{
	struct BLOCK { uintptr_t at; uint32_t size, from; };
	struct PLACE { uint32_t from, bytes, blocks, first; };
	enum { BLOCKS = 1 << 19, PLACES = 1 << 13 };
	BLOCK g_blocks[BLOCKS]; // at: 0 free, 1 was used
	PLACE g_places[PLACES], g_sorted[PLACES];
	std::atomic_flag g_lock = ATOMIC_FLAG_INIT;
	uint32_t g_live = 0, g_count = 0, g_lost = 0;
	bool g_reported = false;
	struct LOCK { LOCK() { while(g_lock.test_and_set(std::memory_order_acquire)) sceKernelDelayThread(20); } ~LOCK() { g_lock.clear(std::memory_order_release); } };
	uint32_t Slot(uintptr_t p) { return (static_cast<uint32_t>(p >> 3) * 2654435761u) >> 13; }
	PLACE& Place(uint32_t from)
	{
		uint32_t i = (from * 2654435761u) >> 19;
		while(g_places[i].from && g_places[i].from != from) i = (i + 1) % PLACES;
		g_places[i].from = from;
		return g_places[i];
	}
	void* Add(void* p, size_t size, void* from)
	{
		if(!p) return p;
		LOCK lock;
		uint32_t i = Slot(reinterpret_cast<uintptr_t>(p)), n = 0;
		while(g_blocks[i].at > 1 && ++n < BLOCKS) i = (i + 1) % BLOCKS;
		if(n >= BLOCKS) return g_lost++, p;
		g_blocks[i] = {reinterpret_cast<uintptr_t>(p), static_cast<uint32_t>(size), static_cast<uint32_t>(reinterpret_cast<uintptr_t>(from))};
		auto& place = Place(g_blocks[i].from);
		place.bytes += size, place.blocks++, g_live += size, g_count++;
		return p;
	}
	void Remove(void* p)
	{
		if(!p) return;
		LOCK lock;
		uint32_t i = Slot(reinterpret_cast<uintptr_t>(p)), n = 0;
		while(g_blocks[i].at != reinterpret_cast<uintptr_t>(p)) { if(!g_blocks[i].at || ++n >= BLOCKS) return void(g_lost++); i = (i + 1) % BLOCKS; }
		auto& place = Place(g_blocks[i].from);
		place.bytes -= g_blocks[i].size, place.blocks--, g_live -= g_blocks[i].size, g_count--;
		g_blocks[i].at = g_blocks[(i + 1) % BLOCKS].at ? 1 : 0;
	}
}
#define FROM __builtin_return_address(0)
extern "C" {
void* __wrap_malloc(size_t n) { return Add(__real_malloc(n), n, FROM); }
void __wrap_free(void* p) { Remove(p); __real_free(p); }
void* __wrap_calloc(size_t a, size_t b) { return Add(__real_calloc(a, b), a * b, FROM); }
void* __wrap_memalign(size_t a, size_t n) { return Add(__real_memalign(a, n), n, FROM); }
void* __wrap_realloc(void* p, size_t n) { Remove(p); return Add(__real_realloc(p, n), n, FROM); }
void* __wrap__Znwj(size_t n) { return Add(__real_malloc(n ? n : 1), n, FROM); }
void* __wrap__Znaj(size_t n) { return Add(__real_malloc(n ? n : 1), n, FROM); }
void* __wrap__ZnwjSt11align_val_t(size_t n, size_t a) { return Add(__real_memalign(a, n), n, FROM); }
void* __wrap__ZnajSt11align_val_t(size_t n, size_t a) { return Add(__real_memalign(a, n), n, FROM); }
void __wrap__ZdlPv(void* p) { __wrap_free(p); }
void __wrap__ZdaPv(void* p) { __wrap_free(p); }
void __wrap__ZdlPvj(void* p, size_t) { __wrap_free(p); }
void __wrap__ZdaPvj(void* p, size_t) { __wrap_free(p); }
void __wrap__ZdlPvSt11align_val_t(void* p, size_t) { __wrap_free(p); }
void __wrap__ZdlPvjSt11align_val_t(void* p, size_t, size_t) { __wrap_free(p); }
void __wrap__ZdaPvSt11align_val_t(void* p, size_t) { __wrap_free(p); }
}
void HostHeapReport()
{
	uint32_t n = 0, live, count;
	{
		LOCK lock;
		live = g_live, count = g_count;
		for(auto& p : g_places) if(p.from) { if(!g_reported) p.first = p.bytes; g_sorted[n++] = p; }
		g_reported = true;
	}
	HostLog("[HEAP] %u KB held in %u blocks by %u places (%u not followed)", live / 1024, count, n, g_lost);
	for(int turn = 0; turn < 2; turn++) // the largest, then those that gained the most
	{
		auto gain = [](const PLACE& p) { return static_cast<int32_t>(p.bytes - p.first); };
		std::partial_sort(g_sorted, g_sorted + std::min<uint32_t>(n, 24), g_sorted + n, [&](const PLACE& a, const PLACE& b) { return turn ? gain(a) > gain(b) : a.bytes > b.bytes; });
		char line[900]; int at = 0;
		for(uint32_t i = 0; i < std::min<uint32_t>(n, 24); i++) at += snprintf(line + at, sizeof(line) - at, " %08X:%u:%u:%d", static_cast<unsigned>(g_sorted[i].from), static_cast<unsigned>(g_sorted[i].bytes / 1024), static_cast<unsigned>(g_sorted[i].blocks), static_cast<int>(gain(g_sorted[i]) / 1024));
		HostLog("[HEAP] %s%s", turn ? "gained" : "largest", line);
	}
}
