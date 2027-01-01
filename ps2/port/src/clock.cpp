// The C library's clock asks the system for the date: 5.4 us for each call, on the console (bench.h, profil=1). The threads
// read it thousands of times per second. The time since the program started costs 0.28 us: the date is worked out from it.
// (Linked with --wrap, see vpk.sh)
#include <psp2/kernel/processmgr.h>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <sys/time.h>

extern "C" int __real_sceKernelLibcGettimeofday(timeval*, void*);

namespace
{
	// of the time since the start, in us: it goes round every 71 minutes. How many times, and in which half it was seen last
	std::atomic<uint32_t> g_turns{0};
	std::atomic<bool> g_ready{false};
	int64_t g_start = 0; // date of the start of the program
	uint32_t g_ahead = 0; // tests: see ClockAhead
	uint32_t Low() { return sceKernelGetProcessTimeLow() + g_ahead; }

	uint64_t Now()
	{
		const uint32_t turns = g_turns.load(std::memory_order_acquire), low = Low();
		return static_cast<uint64_t>((turns >> 1) + ((turns & 1) && !(low >> 31))) << 32 | low;
	}
}

// from one thread, more often than every half hour
void ClockKeep()
{
	const uint32_t half = Low() >> 31, turns = g_turns.load(std::memory_order_relaxed);
	if(half != (turns & 1)) g_turns.store(turns + 1, std::memory_order_release);
}

extern "C" int __wrap_sceKernelLibcGettimeofday(timeval* tv, void* zone)
{
	if(!g_ready.load(std::memory_order_acquire)) return __real_sceKernelLibcGettimeofday(tv, zone);
	const int64_t us = g_start + static_cast<int64_t>(Now());
	if(tv) tv->tv_sec = us / 1000000, tv->tv_usec = us % 1000000;
	return 0;
}

void ClockStart()
{
	timeval tv = {};
	__real_sceKernelLibcGettimeofday(&tv, nullptr);
	ClockKeep();
	g_start = static_cast<int64_t>(tv.tv_sec) * 1000000 + tv.tv_usec - static_cast<int64_t>(Now());
	g_ready.store(true, std::memory_order_release);
}

// Tests (option compteurs): as if the program had been running for so long already, to see its clocks go round. Before the threads
void ClockAhead(uint32_t seconds)
{
	const int64_t before = static_cast<int64_t>(Now());
	g_ahead = seconds * 1000000u;
	ClockKeep();
	g_start -= static_cast<int64_t>(Now()) - before;
}

// std::chrono on top of it divides the microseconds by a million and multiplies them back, on a processor that cannot divide: 1.1 us
extern "C" std::chrono::steady_clock::time_point __wrap__ZNSt6chrono3_V212steady_clock3nowEv()
{
	return std::chrono::steady_clock::time_point(std::chrono::nanoseconds(static_cast<int64_t>(Now()) * 1000));
}

extern "C" std::chrono::system_clock::time_point __real__ZNSt6chrono3_V212system_clock3nowEv();
extern "C" std::chrono::system_clock::time_point __wrap__ZNSt6chrono3_V212system_clock3nowEv()
{
	if(!g_ready.load(std::memory_order_acquire)) return __real__ZNSt6chrono3_V212system_clock3nowEv();
	return std::chrono::system_clock::time_point(std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::microseconds(g_start + static_cast<int64_t>(Now()))));
}
