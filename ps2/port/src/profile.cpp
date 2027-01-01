// Test runs only (bench.h): where each thread is, about a thousand times a second.
//   profil=1        in go.txt: banc/profil.bin, pairs of (pc, lr) for each thread; sim/verif/py/prof45.py reads it. And
//                   banc/chaines.bin: what the stack of the game's thread holds, for the calls it is in (tree45.py)
#include "bench.h"
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/fcntl.h>
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include <psp2/rtc.h>
#include <psp2/kernel/threadmgr.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstdio>

void HostLog(const char*, ...);
extern volatile uint32_t g_hostScanning; // Ee_SubSystem.cpp
extern volatile uint32_t g_hostTurns; // EeExecutor.cpp
extern "C"
{
	extern const char __executable_start[], etext[];
	struct CPU_REGISTERS
	{
		uint32_t size, cpsr, reg[16], tpidrurw, teehbr, sb, st;
	};
	int sceKernelSuspendThreadForVM(SceUID);
	int sceKernelResumeThreadForVM(SceUID);
	int sceKernelGetThreadContextForVM(SceUID, CPU_REGISTERS*, void*);
	SceUID __real_sceKernelCreateThread(const char*, SceKernelThreadEntry, int, SceSize, SceUInt, int, const SceKernelThreadOptParam*);
	// only such threads can be looked at
	SceUID __wrap_sceKernelCreateThread(const char* name, SceKernelThreadEntry entry, int priority, SceSize stack, SceUInt attr, int cores, const SceKernelThreadOptParam* more)
	{
		if(g_bench.profile)
		{
			SceUID uid = __real_sceKernelCreateThread(name, entry, priority, stack, attr | 0x04000000, cores, more);
			if(uid >= 0) return uid;
			HostLog("[PROFILE] thread %s: %08X (priority %X, stack %u, attributes %X, cores %X, option %p)", name, uid, priority, stack, attr, cores, more);
		}
		return __real_sceKernelCreateThread(name, entry, priority, stack, attr, cores, more);
	}
}

namespace
{
	enum { THREADS = 5, MOST = 120000 };
	struct SAMPLE { uint32_t pc, lr; };
	SAMPLE* g_samples[THREADS];
	uint32_t g_counts[THREADS], g_errors[4];
	volatile bool g_go = false, g_stopped = false;
	const int* g_threads;
	// for each second sample of the first thread: 0xFFFFFFFF, pc, lr, sp, n and n times (bytes above sp, what looks like a return address)
	enum { WORDS = 3 << 20, STACK = 8192 };
	uint32_t *g_chains, g_words = 0, g_stackEnd = 0;
	// at each turn of the game's main loop: samples of its thread so far, words of g_chains, us (banc/marques.bin, py/spikes137.py)
	struct MARK { uint32_t sample, word, time; };
	enum { MARKS = 8192 };
	MARK g_marks[MARKS];
	uint32_t g_markCount = 0;
	void Chain(const CPU_REGISTERS& r)
	{
		if(g_words + 5 + STACK / 2 > WORDS) return;
		const uint32_t sp = r.reg[13], text = reinterpret_cast<uint32_t>(__executable_start), end = std::min<uint32_t>(sp + STACK, g_stackEnd);
		uint32_t* to = g_chains + g_words;
		to[0] = 0xFFFFFFFF, to[1] = r.reg[15] | (r.cpsr >> 5 & 1), to[2] = r.reg[14], to[3] = sp;
		uint32_t n = 0;
		for(uint32_t a = sp; a < end; a += 4)
		{
			const uint32_t v = *reinterpret_cast<const volatile uint32_t*>(a);
			if((v & 1) && v - text < static_cast<uint32_t>(etext - __executable_start)) to[5 + n * 2] = a - sp, to[6 + n * 2] = v, n++;
		}
		to[4] = n, g_words += 5 + n * 2;
	}

	int Sampler(SceSize, void*)
	{
		uint32_t seed = 12345, turn = g_hostTurns;
		while(g_go)
		{
			if(turn != g_hostTurns && g_markCount < MARKS)
			{
				turn = g_hostTurns;
				g_marks[g_markCount++] = {g_counts[0], g_words, sceKernelGetProcessTimeLow()};
			}
			for(int t = 0; t < THREADS && g_go; t++)
			{
				const SceUID thread = t == 4 && !g_threads[4] ? g_threads[5] : g_threads[t]; // spu, or iop when that one mixes the sound (son_fil=2)
				if(!thread || g_counts[t] >= MOST) continue;
				if(sceKernelSuspendThreadForVM(thread) < 0) { g_errors[0]++; continue; }
				CPU_REGISTERS r = {};
				r.size = sizeof(r);
				const int e = sceKernelGetThreadContextForVM(thread, &r, nullptr);
				if(t == g_bench.profile - 1 && e >= 0 && (g_counts[t] & 1)) Chain(r);
				if(sceKernelResumeThreadForVM(thread) < 0) g_errors[2]++;
				if(e < 0) { if(!g_errors[1]++) HostLog("[PROFILE] context: %08X", e); continue; }
				g_samples[t][g_counts[t]++] = {(r.reg[15] ^ (t == 3 && g_hostScanning ? 0x40000000 : 0)) | (r.cpsr >> 5 & 1), r.reg[14]}; // see py/scan93.py
			}
			seed = seed * 1103515245 + 12345;
			sceKernelDelayThread(600 + (seed >> 16) % 500);
		}
		g_stopped = true;
		return 0;
	}
}

void ProfileStart(const int* threads)
{
	g_threads = threads;
	if(!g_bench.profile) return;
	for(auto& s : g_samples)
		if(!(s = static_cast<SAMPLE*>(malloc(MOST * sizeof(SAMPLE))))) return HostLog("[PROFILE] no memory");
	if(!(g_chains = static_cast<uint32_t*>(malloc(WORDS * 4)))) return HostLog("[PROFILE] no memory");
	SceKernelThreadInfo info = {};
	info.size = sizeof(info);
	if(sceKernelGetThreadInfo(threads[g_bench.profile - 1], &info) >= 0) g_stackEnd = reinterpret_cast<uint32_t>(info.stack) + info.stackSize;
	g_go = true;
	SceUID thread = __real_sceKernelCreateThread("profile", Sampler, 0x50, 16 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_1, nullptr);
	sceKernelStartThread(thread, 0, nullptr);
}

void ProfileEnd()
{
	if(!g_go) return;
	g_go = false;
	while(!g_stopped) sceKernelDelayThread(1000);
	SceUID fd = sceIoOpen((g_dataDir + "/profil.bin").c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	sceIoWrite(fd, g_counts, sizeof(g_counts));
	for(int t = 0; t < THREADS; t++) sceIoWrite(fd, g_samples[t], g_counts[t] * sizeof(SAMPLE));
	sceIoClose(fd);
	fd = sceIoOpen((g_dataDir + "/chaines.bin").c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	sceIoWrite(fd, g_chains, g_words * 4);
	sceIoClose(fd);
	fd = sceIoOpen((g_dataDir + "/marques.bin").c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	sceIoWrite(fd, g_marks, g_markCount * sizeof(MARK));
	sceIoClose(fd);
	HostLog("[PROFILE] samples: emu %u vif1 %u gs %u vif2 %u spu %u; errors %u %u %u", g_counts[0], g_counts[1], g_counts[2], g_counts[3], g_counts[4], g_errors[0], g_errors[1], g_errors[2]);
}

// what the system's services cost, in ns for a call
void ProfileCalls()
{
	static volatile uint32_t sink;
	auto cost = [](const char* name, int times, auto call) {
		const uint64_t start = sceKernelGetProcessTimeWide();
		for(int i = 0; i < times; i++) call();
		HostLog("[PROFILE] %s: %u ns", name, static_cast<unsigned>((sceKernelGetProcessTimeWide() - start) * 1000 / times));
	};
	cost("steady_clock", 2000, [] { sink = std::chrono::steady_clock::now().time_since_epoch().count(); });
	cost("sceKernelGetProcessTimeLow", 2000, [] { sink = sceKernelGetProcessTimeLow(); });
	cost("sceKernelGetProcessTimeWide", 2000, [] { sink = sceKernelGetProcessTimeWide(); });
	cost("sceKernelGetSystemTimeWide", 2000, [] { sink = sceKernelGetSystemTimeWide(); });
	cost("sceRtcGetCurrentTick", 1000, [] { SceRtcTick t; sceRtcGetCurrentTick(&t); sink = t.tick; });
	cost("sceKernelGetThreadId", 2000, [] { sink = sceKernelGetThreadId(); });
	cost("sceCtrlPeekBufferPositive", 300, [] { SceCtrlData d; sceCtrlPeekBufferPositive(0, &d, 1); sink = d.buttons; });
	cost("sceTouchPeek", 300, [] { SceTouchData d; sceTouchPeek(SCE_TOUCH_PORT_FRONT, &d, 1); sink = d.reportNum; });
	cost("sceKernelDelayThread(50)", 100, [] { sceKernelDelayThread(50); });
	cost("sceKernelDelayThread(250)", 100, [] { sceKernelDelayThread(250); });
}
