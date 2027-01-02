// PS Vita host: checks what is needed, starts the virtual machine on the
// player's own disc image (ux0:data/sm2vita/*.iso), feeds it the pad and
// plays its sound. Data and settings in ux0:data/sm2vita/.
#include <psp2/appmgr.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/cpu.h>
#include <psp2/display.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/touch.h>
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <mutex>
#include <string>
#include "stick.h"
#include "AppConfig.h"
#include "GSH_Gxm.h"
#include "PS2VM.h"
#include "PS2VM_Preferences.h"
#include "PadHandler.h"
#include "Ps2Const.h"
#include "Sm2Probe.h"
#include "VitaCodeArena.h"
#include "block_cache.h"
#include "disc_stream.h"
#include "font.h"
#include "settings.h"
#include "languages.h"
#include "menu.h"
#include "bench.h"
#include "images.h"
#include "sound/SoundHandler.h"
#include "stretch.h"

#define DATA_DIR "ux0:data/sm2vita"

// 365 MB budget (ATTRIBUTE2 in param.sfo): the PS2's memories, the write
// buffers of the GS and the emulator's tables live in the C heap
int _newlib_heap_size_user = 192 * 1024 * 1024;
unsigned int sceUserMainThreadStackSize = 512 * 1024;
unsigned int _pthread_stack_default_user = 1024 * 1024; // translated EE code nests on the C stack

//--------------------------------------------------------------- log and text screen

static SceUID g_log = -1;
// Once the game runs, nobody waits for the memory card: a write takes 10 ms or more there, and the threads that draw have
// things to say too. Up to 0.43 they waited for all the lines being written, up to 0.3 s: the longest pauses came from that.
static std::mutex g_logMutex, g_logCardMutex;
static char g_logText[2][192 * 1024];
static unsigned g_logSize = 0, g_logSide = 0, g_logLost = 0;
static bool g_logLater = false;
static uint32_t g_logSlowest = 0; // us, a write to the card
std::atomic<uint32_t> g_hostLogWait{0}; // us, the longest time a thread spent here

static void LogFlush()
{
	std::lock_guard<std::mutex> card(g_logCardMutex);
	const char* text;
	unsigned size, lost;
	{
		std::lock_guard<std::mutex> lock(g_logMutex);
		text = g_logText[g_logSide], size = g_logSize, lost = g_logLost;
		g_logSide ^= 1, g_logSize = 0, g_logLost = 0;
	}
	if(g_log < 0 || !size) return;
	const uint64_t start = sceKernelGetProcessTimeWide();
	sceIoWrite(g_log, text, size);
	if(lost)
	{
		char line[64];
		sceIoWrite(g_log, line, snprintf(line, sizeof(line), "         [HOST] %u lines of this log are missing\n", lost));
	}
	g_logSlowest = std::max(g_logSlowest, static_cast<uint32_t>(sceKernelGetProcessTimeWide() - start));
}

static int LogThread(SceSize, void*)
{
	for(int n = 1;; n++)
	{
		sceKernelDelayThread(500000);
		LogFlush();
		if(n % 120 == 0) fflush(stderr);
	}
	return 0;
}

static void LogLater()
{
	SceUID thread = sceKernelCreateThread("log", LogThread, 0x60, 16 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_1, nullptr);
	if(thread < 0 || sceKernelStartThread(thread, 0, nullptr) < 0) return;
	std::lock_guard<std::mutex> lock(g_logMutex);
	g_logLater = true;
}

void HostLog(const char* fmt, ...)
{
	char buf[1024];
	const uint64_t start = sceKernelGetProcessTimeWide();
	int n = snprintf(buf, sizeof(buf), "%8.3f ", start / 1e6);
	va_list ap;
	va_start(ap, fmt);
	n += vsnprintf(buf + n, sizeof(buf) - n - 1, fmt, ap);
	va_end(ap);
	n = std::min<int>(n, sizeof(buf) - 2);
	buf[n++] = '\n';
	std::lock_guard<std::mutex> lock(g_logMutex);
	if(!g_logLater)
	{
		if(g_log >= 0) sceIoWrite(g_log, buf, n);
		return;
	}
	if(g_logSize + n > sizeof(g_logText[0]))
		g_logLost++;
	else
		memcpy(g_logText[g_logSide] + g_logSize, buf, n), g_logSize += n;
	const uint32_t spent = static_cast<uint32_t>(sceKernelGetProcessTimeWide() - start);
	if(spent > g_hostLogWait.load(std::memory_order_relaxed)) g_hostLogWait.store(spent, std::memory_order_relaxed);
}

void HostTraceDump(const char* name, const void* data, unsigned size)
{
	std::string path = g_dataDir + "/" + name + ".bin";
	SceUID fd = sceIoOpen(path.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	if(fd < 0) return;
	sceIoWrite(fd, data, size);
	sceIoClose(fd);
	HostLog("[TRACE] %s", path.c_str());
}

static uint32_t* g_text = nullptr;
static int g_textRow = 0;

static void ScreenOpen()
{
	SceUID uid = sceKernelAllocMemBlock("text", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 2 * 1024 * 1024 + 256 * 1024, nullptr);
	void* base = nullptr;
	if(uid < 0 || sceKernelGetMemBlockBase(uid, &base) < 0) return;
	g_text = static_cast<uint32_t*>(base);
	for(int i = 0; i < 960 * 544; i++) g_text[i] = 0xFF201810;
	SceDisplayFrameBuf fb = {};
	fb.size = sizeof(fb);
	fb.base = g_text;
	fb.pitch = 960;
	fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
	fb.width = 960;
	fb.height = 544;
	sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
}

static void Say(uint32_t color, const char* fmt, ...)
{
	char s[81];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(s, sizeof(s), fmt, ap);
	va_end(ap);
	HostLog("%s", s);
	if(!g_text || g_textRow >= 22) return;
	uint32_t* row = g_text + (g_textRow++ * 24 + 8) * 960;
	for(int c = 0; s[c]; c++)
	{
		unsigned ch = static_cast<unsigned char>(s[c]);
		if(ch < 32 || ch > 126) ch = '?';
		for(int y = 0; y < 24; y++)
			for(int x = 0; x < 12; x++)
				if(font12x24[ch - 32][y] >> (11 - x) & 1) row[y * 960 + c * 12 + x] = color;
	}
}

[[noreturn]] static void Stop()
{
	Say(0xFFB0B0B0, " ");
	Say(0xFFB0B0B0, "START : quitter");
	LogFlush();
	fflush(stderr);
	SceCtrlData pad = {};
	while(!(pad.buttons & SCE_CTRL_START))
	{
		sceCtrlPeekBufferPositive(0, &pad, 1);
		sceKernelDelayThread(20000);
	}
	sceKernelExitProcess(0);
	for(;;) {}
}

// EE + VU1 + IOP on one core, GS on the second, sound and pad on the third
extern uint8* g_hostEeRam;
// GSH_Gxm.cpp: when images are shown
extern volatile uint32 g_hostShownUs, g_hostLongestGap;
void HostGap(const char* what, uint32 now, uint32 end);

// what each thread is doing (Sm2Probe.h), looked at every millisecond
HOST_ZONE_SLOT g_hostZone[HOST_THREADS];
static const char* const ZONE_THREADS[HOST_THREADS] = {"emu", "vif1", "gs", "vif2", "spu", "iop"};
static SceUID g_zoneThread[HOST_THREADS];
static const char* const ZONE_NAMES[HOST_THREADS][EMU_ZONES] = {
    {"other", "EE", "OS", "IOP", "SPU", "IPU", "DMA", "VIF", "wait vif", "wait gs", "wait time", "wait iop"},
    {"idle", "VIF", "VU1", "GIF"},
    {"idle", "commands", "vertices", "upload", "texture", "present", "wait gpu"},
    {"idle", "VIF", "VU1", "GIF"},
    {"idle", "mix"},
    {"idle", "run", "SPU"}};

// the last 0.4 s, now and then: who waits for whom
__attribute__((weak)) void HostHeapReport(); // tas/tas.cpp, tests
extern int g_hostSmooth, g_hostSmoothWanted; // GSH_Gxm.cpp
extern uint32 g_hostDepthLoads[2];
static void LogEvents(bool always = false)
{
	static int turn = 0;
	if(g_hostPartsState == 2) HostLog("[PARTS] %s", g_hostParts), g_hostPartsState = 0;
	if(g_hostPartsState == 0) g_hostPartsState = 1;
	if(!always && turn++ % 6 != 5) return;
	uint32 last = g_hostEventCount, first = last - std::min<uint32>(last, HOST_EVENTS / 2);
	uint32 now = last ? g_hostEvents[(last - 1) % HOST_EVENTS].us : 0;
	while(first != last && now - g_hostEvents[first % HOST_EVENTS].us > 400000) first++;
	std::string line;
	for(uint32 i = first; i != last; i++)
	{
		const auto& e = g_hostEvents[i % HOST_EVENTS];
		if(!e.name) continue;
		char text[80];
		snprintf(text, sizeof(text), " %.1f %s %d |", (e.us - g_hostEvents[first % HOST_EVENTS].us) / 1e3, e.name, e.value);
		line += text;
		if(line.size() > 380) HostLog("[EVENTS]%s", line.c_str()), line.clear();
	}
	if(!line.empty()) HostLog("[EVENTS]%s", line.c_str());
	const auto heap = mallinfo();
	HostLog("[STAT] memory: %u KB of the heap used at most, of %u KB; %u KB held now", static_cast<unsigned>(heap.arena / 1024), static_cast<unsigned>(_newlib_heap_size_user / 1024), static_cast<unsigned>(heap.uordblks / 1024));
	if(HostHeapReport) HostHeapReport();
}

// Every second: no new image for a while, or not even a vertical blank of the game? What everybody is doing, then.
static void WatchForHang(CPS2VM& vm)
{
	static uint32 last = 0, quiet = 0, shown = 0;
	uint32 beats = g_hostBeatCount;
	quiet = beats == last ? quiet + 1 : 0;
	last = beats;
	if(!g_hostShownUs) return;
	uint32 now = static_cast<uint32>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
	if(shown == g_hostShownUs || (now - g_hostShownUs < 3000000 && quiet < 2)) return;
	shown = g_hostShownUs; // once for each time it stops
	HostGap("HANG", now, beats);
	HostLog("[HANG] no vertical blank for %u s | emu %d vif1 %d gs %d vif2 %d spu %d iop %d | EE at %08X, IOP at %08X, gs late by %d images", quiet,
	        g_hostZone[HOST_EMU].zone, g_hostZone[HOST_VIF].zone, g_hostZone[HOST_GS].zone, g_hostZone[HOST_VIF2].zone, g_hostZone[HOST_SPU].zone, g_hostZone[HOST_IOP].zone,
	        static_cast<unsigned>(vm.m_ee->m_EE.m_State.nPC), static_cast<unsigned>(vm.m_iop->m_cpu.m_State.nPC), static_cast<int>(vm.GetGSHandler()->GetFramesInFlight()));
	LogEvents(true);
}

std::string HostTimeWaits(); // PS2VM.cpp
extern void (*g_hostListAsked)(uint32); // Ee_SubSystem.cpp
std::string HostScanReport(uint32 lists); // Vif1.cpp
static int g_benchSwitch = 0;
extern int g_hostPieceWays, g_hostPaceOn; // HostPace.h: even steps, and images shown for as long as they were made for
extern volatile uint32_t g_hostSpareTicks, g_hostHurried, g_hostIopHanded, g_hostIopSynced; // PS2VM.cpp
extern int g_eeClockDivider; extern int g_hostListTicks; extern int g_hostQueue; extern int g_vif1Spares; extern unsigned g_vif1SpareUs; extern std::vector<uint32> g_hostListData;
void HostVu1Costs(double seconds);

static void LogZones(uint32 (*counts)[EMU_ZONES], double seconds, CPS2VM& vm, CGSHandler& gs)
{
	static uint64 lastRun[HOST_THREADS];
	std::string line;
	for(int i = 0; i < HOST_THREADS; i++)
	{
		SceKernelThreadInfo info = {};
		info.size = sizeof(info);
		if(!g_zoneThread[i] || sceKernelGetThreadInfo(g_zoneThread[i], &info) < 0) continue;
		uint64 run;
		memcpy(&run, &info.runClocks, 8);
		uint32 all = 0;
		for(int z = 0; z < EMU_ZONES; z++) all += counts[i][z];
		char text[200];
		snprintf(text, sizeof(text), "%s%s %.0f %%:", line.empty() ? "" : " | ", ZONE_THREADS[i], (run - lastRun[i]) / seconds / 1e4);
		line += text, lastRun[i] = run;
		for(int z = 0; z < EMU_ZONES; z++)
			if(counts[i][z] * 200 >= all && all) snprintf(text, sizeof(text), " %s %.0f", ZONE_NAMES[i][z], counts[i][z] * 100.0 / all), line += text;
	}
	HostLog("[STAT] cores: %s", line.c_str());
	auto& q = gs.GetQueue().stats;
	static uint32 last[7];
	uint32 now[7] = {q.wakes, q.syncs, q.syncUs, q.idleUs};
	if(auto worker = vm.m_ee->GetVif1Worker()) now[4] = worker->stats.jobs, now[5] = worker->stats.workUs, now[6] = worker->stats.joinUs;
	uint32 d[7];
	for(int k = 0; k < 7; k++) d[k] = now[k] - last[k], last[k] = now[k];
	HostLog("[STAT] threads: gs woken %.0f/s, waited for %.0f/s (%.1f %% of the time), idle %.1f %%, %u write buffers (waited for %u times) | vif1 %.0f jobs/s, work %.1f %%, waited for %.1f %% | lost signs %u",
	        d[0] / seconds, d[1] / seconds, d[2] / seconds / 1e4, d[3] / seconds / 1e4, gs.m_writeBufferCount.load(), gs.m_writeBufferWaits.exchange(0), d[4] / seconds, d[5] / seconds / 1e4, d[6] / seconds / 1e4, static_cast<unsigned>(g_hostRescued));
	LogEvents();
	auto& v = vm.m_ee->m_vif1Stats;
	static uint32 lastVif[11];
	uint32 nowVif[11] = {v.chains, v.interrupts, v.keptVBlanks};
	for(int k = 0; k < 4; k++) nowVif[3 + k] = v.waitUs[k], nowVif[7 + k] = v.waits[k];
	uint32 e[11];
	for(int k = 0; k < 11; k++) e[k] = nowVif[k] - lastVif[k], lastVif[k] = nowVif[k];
	HostLog("[STAT] geometry: %.1f lists/s, %.0f interrupts/s without the EE (last one left to it: %08X), %.1f vblanks/s without a flip | waits: late %.1f %% (%.0f/s), "
	        "vblank %.1f %% (%.0f/s), register %.1f %% (%.0f/s, last %08X), other %.1f %% (%.0f/s)",
	        e[0] / seconds, e[1] / seconds, v.lastUnknown.load(), e[2] / seconds, e[3] / seconds / 1e4, e[7] / seconds, e[4] / seconds / 1e4, e[8] / seconds,
	        e[5] / seconds / 1e4, e[9] / seconds, v.lastRegister, e[6] / seconds / 1e4, e[10] / seconds);
	static uint32 lastTold[3] = {};
	const uint32 told[3] = {v.toldEarly, v.waitUs[4], v.waits[4]};
	HostLog("[STAT] list in reserve: %.1f lists/s told early, the game had to wait for their memory %.1f %% (%.0f/s); since the start, textures freed meanwhile %u (%u still read), parts from the disc %u (%u)%s", (told[0] - lastTold[0]) / seconds, (told[1] - lastTold[1]) / seconds / 1e4, (told[2] - lastTold[2]) / seconds, v.toldFrees, v.toldFreesUsed, v.toldWrites, v.toldWritesUsed, v.toldWrong ? " | THE END OF ONE is wrong" : "");
	memcpy(lastTold, told, sizeof(told));
	static uint32 lastSpare = 0, lastHurried = 0;
	const uint32 spare = g_hostSpareTicks, hurried = g_hostHurried;
	HostLog("[STAT] rhythm: %.1f M/s given to the EE while it was ahead, %.1f vertical blanks/s brought forward for a finished image", (spare - lastSpare) / seconds / 1e6, (hurried - lastHurried) / seconds);
	HostLog("[STAT] waited for the time at: %s", HostTimeWaits().c_str());
	lastSpare = spare, lastHurried = hurried;
	static uint32 lastHanded = 0, lastSynced = 0;
	const uint32 handed = g_hostIopHanded, synced = g_hostIopSynced;
	static uint32 lastWhy[2][SYNC_REASONS] = {};
	float why[2][SYNC_REASONS];
	for(int i = 0; i < SYNC_REASONS; i++)
	{
		const uint32 now[2] = {g_hostIopWhy[i], g_hostIopWhySteps[i]};
		for(int k = 0; k < 2; k++) why[k][i] = (now[k] - lastWhy[k][i]) / seconds, lastWhy[k][i] = now[k];
	}
	HostLog("[STAT] sound and disc: %.0f batches/s on their own thread, %.0f/s by the EE's (steps): asked %.0f (%.0f), blanks %.0f (%.0f), nothing to do %.0f (%.0f), other %.0f (%.0f)", (handed - lastHanded) / seconds, (synced - lastSynced) / seconds,
	        why[0][0], why[1][0], why[0][1], why[1][1], why[0][2], why[1][2], why[0][3], why[1][3]);
	lastHanded = handed, lastSynced = synced;
	HostVu1Costs(seconds);
	static uint32 lastTwin[10];
	uint32 nowTwin[10] = {v.twins, v.twinsWrong, v.twinFirstUs, v.twinSecondUs, v.twinScanUs, v.twinGapUs, v.twinTailUs, v.twinFillUs, v.twinObjects, v.twinLargestUs};
	uint32 w[10];
	for(int k = 0; k < 10; k++) w[k] = nowTwin[k] - lastTwin[k], lastTwin[k] = nowTwin[k];
	if(uint32 n = std::max(1u, w[0]); w[0] || w[1])
	{
		static uint32 lastTaken = 0;
		static uint32 lastWalk = 0;
		SceKernelThreadInfo info = {};
		info.size = sizeof(info);
		if(g_zoneThread[HOST_VIF2]) sceKernelGetThreadInfo(g_zoneThread[HOST_VIF2], &info);
		HostLog("[STAT] two halves: %.1f lists/s (%u wrong starts), first %.1f ms, second %.1f ms (%.1f to go to its start, %.1f of them to fill its memory), %u %% cut at an object, longest part %.1f ms, apart by %.1f ms, %.1f ms to end the list, last cut at %u of %u | on core %d, taken back %.0f times/s | %.2f ms to look at the list before, fill %u/256",
		        w[0] / seconds, w[1], w[2] / 1e3 / n, w[3] / 1e3 / n, w[4] / 1e3 / n, w[7] / 1e3 / n, w[8] * 100 / n, w[9] / 1e3 / n, w[5] / 1e3 / n, w[6] / 1e3 / n, v.twinGroup.load(), v.twinGroups.load(), info.lastExecutedCpuId, (info.threadPreemptCount - lastTaken) / seconds, (v.twinWalkUs - lastWalk) / 1e3 / n, v.twinFillCost.load());
		lastWalk = v.twinWalkUs;
		static uint32 lastStart[2] = {};
		const uint32 start[2] = {v.twinAskedUs, v.twinWakeUs};
		HostLog("[STAT] start of the second half: asked after %.2f ms, there %.2f ms later, on its way %.2f ms", (start[0] - lastStart[0]) / 1e3 / n, (start[1] - lastStart[1]) / 1e3 / n, (w[4] - (start[0] - lastStart[0]) - (start[1] - lastStart[1])) / 1e3 / n);
		lastStart[0] = start[0], lastStart[1] = start[1];
		HostLog("[STAT] pieces gone through on the way, for a list: %s", HostScanReport(n).c_str());
		lastTaken = info.threadPreemptCount;
		static uint32 lastSpares[2] = {};
		const uint32 spares[2] = {v.spares, v.spareUs};
		HostLog("[STAT] end of the first half: %.2f parts a list done by the second thread, %.1f ms", double(spares[0] - lastSpares[0]) / n, (spares[1] - lastSpares[1]) / 1e3 / n);
		lastSpares[0] = spares[0], lastSpares[1] = spares[1];
	}
}

// The fourth core belongs to the system, unless a plugin such as CapUnlocker lets programs use it.
// Tried by a thread of its own: if that core never runs it, the program goes on with three.
static struct
{
	volatile int result = 0, core = -1;
	volatile uint32 us = 0;
	volatile bool done = false;
} g_core4;

static uint32 TimeLoop()
{
	uint64 start = sceKernelGetProcessTimeWide();
	uint32 x = 1;
	for(int i = 0; i < 500000; i++)
	{
		x = x * 0x01000193 + i;
		__asm__ volatile("" : "+r"(x));
	}
	return static_cast<uint32>(sceKernelGetProcessTimeWide() - start);
}

static int TryFourthCore(SceSize, void*)
{
	g_core4.result = sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_SYSTEM);
	if(g_core4.result >= 0)
	{
		sceKernelDelayThread(1000);
		g_core4.core = sceKernelGetCpuId();
		g_core4.us = TimeLoop();
	}
	g_core4.done = true;
	return sceKernelExitDeleteThread(0);
}

static bool HasFourthCore()
{
	SceUID thread = sceKernelCreateThread("core4", TryFourthCore, 0xA0, 16 * 1024, 0, SCE_KERNEL_CPU_MASK_USER_ALL, nullptr);
	if(thread < 0 || sceKernelStartThread(thread, 0, nullptr) < 0) return false;
	for(int i = 0; i < 250 && !g_core4.done; i++) sceKernelDelayThread(2000);
	bool usable = g_core4.done && g_core4.core == 3;
	HostLog("[HOST] fourth core: %s (affinity %X, on core %d, test loop %u us, %u us on this one)", usable ? "usable" : g_core4.done ? "kept by the system" : "does not run anything",
	        g_core4.result, g_core4.core, static_cast<unsigned>(g_core4.us), static_cast<unsigned>(TimeLoop()));
	return usable;
}

extern int g_vif1Split;
extern volatile uint32_t g_hostRescued; // Sleeper.h
static int g_cityNever = 0;
static int g_spuCore = 1; // option spu_coeur, the same for the sound
static int g_iopCore = 1; // option iop_coeur: 1, with the GS thread; 3, with the second half of the geometry; 13, where there is room; 10, or on the main thread's while that one waits
static int g_watchUs = 5000; // option guet: between two looks at what the threads do, for the log. At 1000 it takes 1.1 ms of each image from the drawing thread
static int g_twinPriority = 0x40; // option vif2_prio: the second half of the geometry, on the core that the system uses too: with A0 (up to 0.47) threads of it with 40 to 4F took a fifth of its time
static int g_iopPriority = 0x90, g_spuPriority = 0x90; // options iop_prio, spu_prio (hexadecimal; the others: A0, more is after them)
void HostThreadStart(const char* name)
{
	std::string n = name;
	// options iop_coeur, spu_coeur: one digit for each core allowed (0, 1, 2; 3: the system's)
	auto cores = [](int option) {
		int mask = option == 0 ? SCE_KERNEL_CPU_MASK_USER_0 : 0;
		for(; option; option /= 10) mask |= option % 10 == 3 ? SCE_KERNEL_CPU_MASK_SYSTEM : SCE_KERNEL_CPU_MASK_USER_0 << option % 10;
		return mask;
	};
	int mask = n == "emu" ? SCE_KERNEL_CPU_MASK_USER_0 : n == "gs" ? SCE_KERNEL_CPU_MASK_USER_1 : n == "spu" && g_vif1Split ? cores(g_spuCore) : n == "iop" ? cores(g_iopCore) : n == "vif2" || n == "video2" ? SCE_KERNEL_CPU_MASK_SYSTEM : SCE_KERNEL_CPU_MASK_USER_2;
	// the sound comes in short jobs, on the core with the most time left: before the others
	int priority = n == "sound" ? 0x40 : n == "spu" ? g_spuPriority : n == "iop" ? g_iopPriority : n == "vif2" || n == "video2" ? g_twinPriority : 0xA0;
	int r1 = sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), mask);
	int r2 = sceKernelChangeThreadPriority(sceKernelGetThreadId(), priority);
	for(int i = 0; i < HOST_THREADS; i++) if(n == ZONE_THREADS[i]) g_zoneThread[i] = sceKernelGetThreadId();
	HostLog("[HOST] thread %s: core mask %X (%X), priority %X (%X)", name, mask, r1, priority, r2);
}

fs::path CAppConfig::GetBasePath() const
{
	return fs::path(g_dataDir);
}

//--------------------------------------------------------------- options

void HostMemoryTest(); // memory_test.cpp
extern int g_hostBlend, g_hostLayers, g_hostSmoke;
extern "C" int g_hostMeshPause;
static int g_compare = 0; // 1: of each thirty seconds, five without the buildings by the GPU, for the log (measured from 0.34 to 0.37)
static int g_measure = 0; // mesure=1: five seconds in thirty without the city (what 0.43 did)
// alterner=n, for the bench: two settings in turn during the same run (two runs never show the same scene). 1: the IOP on its
// own thread, or not; 2: that thread on core 1, or 3; 3: the scenery by the CPU, or the GPU; 4: that thread on core 1, or either of 1 and 3; 5: no city
// 6: where the list is cut, from what is in it or from the one before; 7: bonus=8, or 1; 9: the list in reserve, or not
extern int g_hostListWalk, g_hostListAges; // Ee_SubSystem.cpp
static int g_alternate = 0;
static void Alternate(int second)
{
	static const char* const names[] = {"", "OTHER SETTING: IOP on its own thread", "OTHER SETTING: IOP on core 1", "OTHER SETTING: scenery by the CPU", "OTHER SETTING: IOP on core 1 only", "OTHER SETTING: no city", "OTHER SETTING: list cut as the one before", "OTHER SETTING: twice its share of the EE at most (bonus=1)", "OTHER SETTING: one place for each known piece", "OTHER SETTING: no list in reserve"};
	if(g_alternate < 1 || g_alternate > 9) return;
	const int other = second / 2 % 4 == 1 || second / 2 % 4 == 2; // the scene goes on: neither is always the later one
	g_hostVariantName = names[g_alternate];
	if(other == g_hostVariant) return;
	if(g_alternate == 1) g_hostIopAsked = other;
	if(g_alternate == 2 && g_zoneThread[HOST_IOP] > 0) sceKernelChangeThreadCpuAffinityMask(g_zoneThread[HOST_IOP], other ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_SYSTEM);
	if(g_alternate == 3) g_hostMeshPause = other;
	if(g_alternate == 5) g_hostCityOff = other;
	if(g_alternate == 6) g_hostListWalk = !other;
	if(g_alternate == 7) g_hostSpare = other ? 1 : 8;
	if(g_alternate == 8) g_hostPieceWays = other ? 1 : 2;
	if(g_alternate == 9) g_hostQueue = other ? 0 : 1;
	if(g_alternate == 4 && g_zoneThread[HOST_IOP] > 0) sceKernelChangeThreadCpuAffinityMask(g_zoneThread[HOST_IOP], other ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_SYSTEM);
	g_hostVariant = other;
}
extern int g_hostStrips, g_hostMeshes, g_hostBoxes, g_hostPeople, g_hostWalls, g_hostQuads, g_hostConversions, g_hostPalettes, g_hostShuffle, g_hostPolls, g_hostSameDraw, g_hostIndexLists;
static int g_hostIop = 1; // the IOP's code translated ahead of time (option iop=0: by the JIT)
uint32 (*IopBlockFind(CMIPS&, uint32, uint32))(CMIPS*, uint32); // ../iop
extern uint32 (*(*g_hostBlockFind)(CMIPS&, uint32, uint32))(CMIPS*, uint32); // BasicBlock.cpp
extern bool g_hostEeNative, g_hostVu1Native, g_hostTrace;
extern int g_vif1Mode;
extern int g_vif1Split;
extern int g_hostVideoThreads; // IpuPicture.h
extern volatile uint32 g_hostVideoMade[4];
extern int g_eeClockDivider;
extern uint32_t g_hostIopBatch; // PS2VM.cpp
extern uint32_t g_hostSlowMs; // images.cpp
extern int g_soundThread;
extern unsigned g_vu1From, g_vu1To;
extern int g_hostReadAhead;
extern int g_hostSpeed; // FrameLimiter.cpp

static struct
{
	int limit = 1;    // hold the PS2's speed when the console is faster
	int log = 1;      // 2: textures too, for comparisons
	int blend = 0;    // see g_hostBlend
	int ee = 1, vu1 = 1; // translated code; 0: Play!'s JIT, to find out where a fault comes from
	int vif1 = 3;  // geometry on the third core (0: with the rest)
	int clock = 8; // see g_eeClockDivider
	int sound = 2; // see g_soundThread (not in the file: only for tests). 1, another thread: both are on the core of the GS thread, and they wait for each other
	int strips = 1;  // see g_hostStrips (only for tests too)
	int stretch = 1; // sound stretched to the game's real speed (stretch.h); 0: holes instead
	int stick = 1; // see stick.h (not in the file)
	int speed = 100; // percent of the PS2's (85 in 0.30 and 0.31)
	int cores = 4; // 4: half of the geometry on the core of the system, if it can be used
	int scenes = 1;  // 0: a cutscene whose sound is late stays behind the loading screen, as in the game (scene.cpp)
} g_options;

void ClockStart(); // clock.cpp
void ClockKeep();
void ClockAhead(uint32_t seconds);

static bool g_benchPage = false;
static bool g_soundFile = false;
static void LoadOptions()
{
	const std::string file = g_dataDir + "/options.txt";
	const char* path = file.c_str();
	const char* clockHelp = "\n# 1 = tout calculer (ralentit), 8 = le jeu saute des images et ralentit moins, 14 = encore moins mais les videos prennent du retard\n";
	const char* coresHelp = "\n# 4 = utiliser aussi le coeur du systeme (demande le plugin CapUnlocker), 3 = ne pas l'utiliser\n";
	const char* stretchHelp = "\n# son : 1 = etire a la vitesse du jeu, sans coupures, 0 = coupures quand le jeu ralentit\n";
	const char* speedHelp = "\n# vitesse du jeu, en % de celle de la PS2 : 100 = la vraie vitesse, 85 = un peu plus lent (tout suit : personnages, son, chronos)\n";
	if(FILE* f = fopen(path, "r"))
	{
		std::string text;
		bool hasCores = false, hasClock = false, hasStretch = false, hasSpeed = false;
		char line[256];
		while(fgets(line, sizeof(line), f))
		{
			int v;
			if(sscanf(line, "ombres=%d", &v) == 1) g_settings.shadows = v;
			if(sscanf(line, "distance=%d", &v) == 1) g_settings.distance = v;
			if(sscanf(line, "page=%d", &v) == 1) g_benchPage = v != 0;
			if(sscanf(line, "foule=%d", &v) == 1) g_settings.crowd = std::clamp(v, 1, 100);
			if(sscanf(line, "detail=%d", &v) == 1) g_settings.detail = std::clamp(v, 20, 200);
			if(sscanf(line, "circulation=%d", &v) == 1) g_settings.cars = std::clamp(v, 1, 100);
			if(sscanf(line, "limite=%d", &v) == 1) g_options.limit = v;
			if(sscanf(line, "scenes=%d", &v) == 1) g_options.scenes = v;
			if(sscanf(line, "melange=%d", &v) == 1) g_options.blend = v;
			if(sscanf(line, "journal=%d", &v) == 1) g_options.log = v;
			if(sscanf(line, "ee_natif=%d", &v) == 1) g_options.ee = v;
			if(sscanf(line, "vu1_natif=%d", &v) == 1) g_options.vu1 = v;
			if(sscanf(line, "vif1_fil=%d", &v) == 1) g_options.vif1 = v;
			if(sscanf(line, "coeurs=%d", &v) == 1) g_options.cores = v, hasCores = true;
			if(sscanf(line, "son_fil=%d", &v) == 1) g_options.sound = v;
			if(sscanf(line, "iop_fil=%d", &v) == 1) g_hostIopThread = v;
			if(sscanf(line, "video_fils=%d", &v) == 1) g_hostVideoThreads = std::clamp(v, -1, 2); // the films: other threads that help; -1: as up to 0.53
			if(sscanf(line, "iop_coeur=%d", &v) == 1) g_iopCore = v;
			if(sscanf(line, "spu_coeur=%d", &v) == 1) g_spuCore = v;
			if(sscanf(line, "iop_prio=%x", &v) == 1) g_iopPriority = v;
			if(sscanf(line, "vif2_prio=%x", &v) == 1) g_twinPriority = v;
			if(sscanf(line, "iop_lot=%d", &v) == 1) g_hostIopBatch = v * 36864; // ms
			if(sscanf(line, "spu_prio=%x", &v) == 1) g_spuPriority = v;
			if(sscanf(line, "ville=%d", &v) == 1) g_cityNever = !v, g_hostCityOff = !v; // to know what it costs
			if(sscanf(line, "lissage=%d", &v) == 1) g_hostSmoothWanted = std::clamp(v, 0, 2); // smooth edges
			if(sscanf(line, "bandes=%d", &v) == 1) g_options.strips = v;
			if(sscanf(line, "immeubles=%d", &v) == 1) g_hostMeshes = v;
			if(sscanf(line, "boites=%d", &v) == 1) g_hostBoxes = v;
			if(sscanf(line, "passants=%d", &v) == 1) g_hostPeople = v;
			if(sscanf(line, "murs=%d", &v) == 1) g_hostWalls = v;
			if(sscanf(line, "facades=%d", &v) == 1) g_hostQuads = v;
			if(sscanf(line, "coupe=%d", &v) == 1) g_hostListWalk = v;
			if(sscanf(line, "ages=%d", &v) == 1) g_hostListAges = v;
			if(sscanf(line, "mesure=%d", &v) == 1) g_measure = v;
			if(sscanf(line, "comparer=%d", &v) == 1) g_compare = v;
			if(sscanf(line, "alterner=%d", &v) == 1) g_alternate = v;
			if(sscanf(line, "lent=%d", &v) == 1 && v > 0) g_hostSlowMs = v;
			if(sscanf(line, "textures=%d", &v) == 1) g_hostConversions = g_hostPalettes = g_hostShuffle = v;
			if(sscanf(line, "reveils=%d", &v) == 1) g_hostPolls = v;
			if(sscanf(line, "iop=%d", &v) == 1) g_hostIop = v;
			// only for tests too: see Sm2Probe.h and disc_stream.cpp
			if(sscanf(line, "avance=%d", &v) == 1) g_hostEarly = v;
			if(sscanf(line, "bonus=%d", &v) == 1) g_hostSpare = v;
			if(sscanf(line, "morceaux=%d", &v) == 1) g_hostPieceWays = v;
			if(sscanf(line, "pas=%d", &v) == 1) g_hostPaceOn = v;
			if(sscanf(line, "lieux=%d", &v) == 1) g_hostPlaces = v; // the places of the big map on the small one
			if(sscanf(line, "textes=%d", &v) == 1) g_hostTexts = std::clamp(v, 0, 5); // languages.h
			if(sscanf(line, "voix=%d", &v) == 1) g_hostVoices = std::clamp(v, 0, 5);
			if(sscanf(line, "son_fichier=%d", &v) == 1) g_soundFile = v && g_bench.on;
			if(sscanf(line, "toiles=%d", &v) == 1) ee_webs_far = v > 0 ? v : 1e30f; // m: the webs with a larger sphere look for walls point by point, 0: never (ee_webs.h)
			if(sscanf(line, "toiles_min=%d", &v) == 1) ee_webs_least = v; // tests: spheres of at least so many metres
			if(sscanf(line, "toiles_controle=%d", &v) == 1) ee_webs_check = v; // tests: the way of the game as well, and both compared
			if(sscanf(line, "mouvements=%d", &v) == 1) g_hostAnims = v; // the movements already opened stay in memory (anims.cpp). 0: never, 2: tests, opened again and compared
			if(sscanf(line, "mouvements_place=%d", &v) == 1) g_hostAnimsRoom = v ? std::clamp(v, 64, 180) : 0; // tests: KB of the game's own store
			if(sscanf(line, "fumee=%d", &v) == 1) g_hostSmoke = v; // tests: see GSH_Gxm.cpp
			if(sscanf(line, "couches=%d", &v) == 1) g_hostLayers = std::clamp(v, 1, 100); // tests: what is blended, so many times
			if(sscanf(line, "bascule=%d", &v) == 1) g_benchSwitch = v; // tests: from one pace to the other every so many seconds
			if(sscanf(line, "compteurs=%d", &v) == 1 && v > 0) ClockAhead(v), Gxm::g_refreshAhead = static_cast<unsigned>(v * 59.94); // tests: the clocks of a game that lasts, see clock.cpp
			if(sscanf(line, "memoire=%d", &v) == 1) g_hostSameDraw = v; // tests
			if(sscanf(line, "listes_tri=%d", &v) == 1) g_hostIndexLists = v; // tests
			if(sscanf(line, "guet=%d", &v) == 1 && v > 0) g_watchUs = v;
			if(sscanf(line, "liste=%d", &v) == 1) g_hostListTicks = v;
			if(sscanf(line, "reserve=%d", &v) == 1) g_hostQueue = v;
			if(sscanf(line, "reprises=%d", &v) == 1) g_vif1Spares = v;
			if(sscanf(line, "listes=%d", &v) == 1 && v) g_hostListData.resize(4000000);
			if(sscanf(line, "reprises_us=%d", &v) == 1) g_vif1SpareUs = v;
			if(sscanf(line, "quartiers=%d", &v) == 1) g_hostStreamer = v;
			if(sscanf(line, "lecture=%d", &v) == 1) g_hostReadAhead = v;
			if(sscanf(line, "son_etire=%d", &v) == 1) g_options.stretch = v, hasStretch = true;
			if(sscanf(line, "stick=%d", &v) == 1) g_options.stick = v;
			if(sscanf(line, "vitesse=%d", &v) == 1) g_options.speed = v, hasSpeed = true;
			if(sscanf(line, "horloge=%d", &v) == 1) g_options.clock = v, hasClock = true, text += "horloge=%\n";
			else text += line;
		}
		fclose(f);
		if(!hasCores) // a file from an older version, where horloge was a test
		{
			g_options.clock = 8;
			if(!hasClock) text += std::string(clockHelp) + "horloge=%\n";
			text.replace(text.find("horloge=%"), 9, "horloge=8");
			text += std::string(coresHelp) + "coeurs=4\n";
			if(FILE* f = fopen(path, "w")) fputs(text.c_str(), f), fclose(f);
			HostLog("[HOST] options.txt brought up to date: horloge=8, coeurs=4");
		}
		if(!hasStretch) // since 0.22
			if(FILE* f = fopen(path, "a")) fprintf(f, "%sson_etire=%d\n", stretchHelp, g_options.stretch), fclose(f);
		if(!hasSpeed) // since 0.30
			if(FILE* f = fopen(path, "a")) fprintf(f, "%svitesse=%d\n", speedHelp, g_options.speed), fclose(f);
	}
	else if(FILE* f = fopen(path, "w"))
	{
		fprintf(f, "# ombres des immeubles : 0 non (plus rapide), 1 oui\nombres=%d\n"
		           "# distance d'affichage : 0 = celle du jeu, sinon par exemple 300 ou 150\ndistance=%d\n"
		           "# limiter a la vitesse de la PS2 : 1 oui, 0 non\nlimite=%d\n"
		           "# transparences : laisser 0\nmelange=%d\n"
		           "%shorloge=%d\n%scoeurs=%d\n%sson_etire=%d\n%svitesse=%d\n",
		        g_settings.shadows, g_settings.distance, g_options.limit, g_options.blend, clockHelp, g_options.clock, coresHelp, g_options.cores, stretchHelp, g_options.stretch, speedHelp, g_options.speed);
		fclose(f);
	}
	Menu::Load(g_dataDir.c_str(), !g_bench.on || g_benchPage); // a test keeps to its own options, unless page=1
	g_hostSmooth = g_hostSmoothWanted;
	g_hostSpeed = std::clamp(g_options.speed, 25, 100);
	HostLog("[HOST] options: stick %d, vitesse %d, ombres %d, distance %d, limite %d, melange %d, ee_natif %d, vu1_natif %d, vif1_fil %d, horloge %d, coeurs %d, son_fil %d, son_etire %d, bandes %d, immeubles %d, boites %d, passants %d, murs %d, facades %d, coupe %d, mesure %d, comparer %d, avance %d, bonus %d, textures %d, reveils %d, iop %d, iop_fil %d", g_options.stick, g_hostSpeed, g_settings.shadows, g_settings.distance, g_options.limit, g_options.blend, g_options.ee, g_options.vu1, g_options.vif1, g_options.clock, g_options.cores, g_options.sound, g_options.stretch, g_options.strips, g_hostMeshes, g_hostBoxes, g_hostPeople, g_hostWalls, g_hostQuads, g_hostListWalk, g_measure, g_compare, g_hostEarly, g_hostSpare, g_hostConversions, g_hostPolls, g_hostIop, g_hostIopThread);
	g_hostBlockFind = g_hostIop ? IopBlockFind : nullptr;
	g_hostTrace = g_options.log > 1;
	g_hostBlend = g_options.blend;
	g_hostStrips = g_options.strips;
	g_hostEeNative = g_options.ee != 0;
	g_hostVu1Native = g_options.vu1 != 0;
	g_vif1Mode = std::clamp(g_options.vif1, 0, 3);
	g_soundThread = g_options.sound;
	g_eeClockDivider = std::clamp(g_options.clock, 1, 30);
	// a value above 4 cuts the geometry at that group of objects, for tests
	bool fourth = HasFourthCore();
	g_vif1Split = (g_options.cores < 4 || !fourth) ? 0 : g_options.cores == 4 ? 1 : g_options.cores;
	if(!g_vif1Split) g_hostVideoThreads = std::min(g_hostVideoThreads, 1); // the second one is on the fourth core
	if(g_options.vu1 >= 1000) g_vu1From = g_options.vu1 / 1000 - 1, g_vu1To = g_options.vu1 % 1000; // (from + 1) * 1000 + to
}

// The PAL game's own engine switches (see main_libretro.cpp, Sm2ApplyOptions):
// flags at *(0x608CC0) + 4 + 4 * i, 83 = DISABLE_STENCIL_SHADOWS, read every
// frame; far clip plane and its inverse at 0x5E57D0 / 0x5E57D8.
static void ApplyOptions(uint8* ram)
{
	auto rd = [ram](uint32 a) { uint32 v; memcpy(&v, ram + a, 4); return v; };
	if(rd(0x6086A4) != 0x668A98) return;
	if(g_options.stick)
	{
		static FineStick stick;
		const bool had = stick.found;
		stick.Apply(ram);
		if(stick.found != had) HostLog("[HOST] the hero's axes: %s, %08X", stick.found ? "found" : "lost", stick.axes);
	}
	uint32 options = rd(0x608CC0);
	if(options && options + 4 + 4 * 145 <= PS2::EE_RAM_SIZE)
	{
		uint32 v = g_settings.shadows ? 0 : 1, off = g_hostCityOff ? 1 : 0;
		memcpy(ram + options + 4 + 4 * 83, &v, 4);
		memcpy(ram + options + 4 + 4 * 85, &off, 4); // DISABLE_RENDER_RGNS, the same
	}
	SettingsApply(ram);
	SceneApply(ram, g_options.scenes != 0);
}

//--------------------------------------------------------------- pad

// Reading the buttons and the screen takes 30 us or more, more than 300 when the cores are busy: not on the EE's core
class CPadReader
{
public:
	void Get(SceCtrlData& pad, SceTouchData& touch)
	{
		if(!m_started)
		{
			m_started = true;
			SceUID thread = sceKernelCreateThread("pad", ThreadEntry, 0x40, 16 * 1024, 0, g_vif1Split ? SCE_KERNEL_CPU_MASK_SYSTEM : SCE_KERNEL_CPU_MASK_USER_2, nullptr);
			if(thread >= 0 && g_vif1Split && sceKernelChangeThreadCpuAffinityMask(thread, SCE_KERNEL_CPU_MASK_SYSTEM) < 0) sceKernelChangeThreadCpuAffinityMask(thread, SCE_KERNEL_CPU_MASK_USER_2);
			auto self = this;
			m_alone = thread >= 0 && sceKernelStartThread(thread, sizeof(self), &self) >= 0;
		}
		if(!m_alone || !m_read.load(std::memory_order_acquire)) return Read(pad, touch);
		std::lock_guard<std::mutex> lock(m_mutex);
		pad = m_pad, touch = m_touch;
	}

private:
	static void Read(SceCtrlData& pad, SceTouchData& touch)
	{
		sceCtrlPeekBufferPositive(0, &pad, 1);
		sceTouchPeek(SCE_TOUCH_PORT_FRONT, &touch, 1);
	}
	static int ThreadEntry(SceSize, void* arg)
	{
		auto& self = **static_cast<CPadReader**>(arg);
		while(1)
		{
			SceCtrlData pad = {};
			SceTouchData touch = {};
			Read(pad, touch);
			{
				std::lock_guard<std::mutex> lock(self.m_mutex);
				self.m_pad = pad, self.m_touch = touch;
			}
			self.m_read.store(true, std::memory_order_release);
			sceKernelDelayThread(8000);
		}
		return 0;
	}

	bool m_started = false, m_alone = false;
	std::atomic<bool> m_read{false};
	std::mutex m_mutex;
	SceCtrlData m_pad = {};
	SceTouchData m_touch = {};
};
static CPadReader g_padReader;

class CPH_Vita : public CPadHandler
{
public:
	void Update(uint8* ram) override
	{
		using C = PS2::CControllerInfo;
		SceCtrlData pad = {};
		SceTouchData touch = {};
		g_padReader.Get(pad, touch);
		if(g_bench.on)
		{
			BenchVBlank(static_cast<uint32>(sm2_ctr[SM2_VBLANKS]));
			if(static uint32 nextSwitch = g_benchSwitch * 50; g_benchSwitch > 0 && static_cast<uint32>(sm2_ctr[SM2_VBLANKS]) >= nextSwitch)
			{
				nextSwitch = static_cast<uint32>(sm2_ctr[SM2_VBLANKS]) + g_benchSwitch * 50, g_hostPaceOn = g_hostPaceOn == 3 ? 1 : 3;
				HostLog("[MENU] saved: by the test, pace %d", g_hostPaceOn);
			}
			auto p = g_bench.tour.empty() ? BenchPad(static_cast<uint32>(sm2_ctr[SM2_VBLANKS])) : BenchTour(ram, static_cast<uint32>(sm2_ctr[SM2_VBLANKS]));
			pad.buttons = p->buttons, pad.lx = p->axes[0], pad.ly = p->axes[1], pad.rx = p->axes[2], pad.ry = p->axes[3], touch.reportNum = 0;
		}
		{
			Menu::PAD left = {pad.buttons, pad.lx, pad.ly, pad.rx, pad.ry};
			Menu::Update(ram, left);
			pad.buttons = left.buttons, pad.lx = left.lx, pad.ly = left.ly, pad.rx = left.rx, pad.ry = left.ry;
		}
		// L1, R1, L3, R3 are the corners of the screen (1920 x 1088 units)
		bool corner[4] = {(pad.buttons & SCE_CTRL_L1) != 0, (pad.buttons & SCE_CTRL_R1) != 0};
		for(uint32 i = 0; i < touch.reportNum; i++)
		{
			int x = touch.report[i].x, y = touch.report[i].y;
			if(x < 600 || x > 1320) corner[(x > 960 ? 1 : 0) + (y > 544 ? 2 : 0)] = true;
		}
		static const struct
		{
			C::BUTTON button;
			uint32 mask;
		} map[] = {
		    {C::DPAD_UP, SCE_CTRL_UP}, {C::DPAD_DOWN, SCE_CTRL_DOWN}, {C::DPAD_LEFT, SCE_CTRL_LEFT}, {C::DPAD_RIGHT, SCE_CTRL_RIGHT},
		    {C::SELECT, SCE_CTRL_SELECT}, {C::START, SCE_CTRL_START}, {C::SQUARE, SCE_CTRL_SQUARE}, {C::TRIANGLE, SCE_CTRL_TRIANGLE},
		    {C::CIRCLE, SCE_CTRL_CIRCLE}, {C::CROSS, SCE_CTRL_CROSS}, {C::L2, SCE_CTRL_LTRIGGER}, {C::R2, SCE_CTRL_RTRIGGER},
		};
		auto axis = [](uint8 v) -> uint8 { return v > 0x7F - 20 && v < 0x7F + 20 ? 0x7F : v; };
		uint8 leftX = axis(pad.lx), leftY = axis(pad.ly);
		if(g_options.stick) leftX = pad.lx, leftY = pad.ly, FineStick::Centre(leftX, leftY);
		for(auto* pads : m_interfaces)
		{
			for(auto& m : map) pads->SetButtonState(0, m.button, (pad.buttons & m.mask) != 0, ram);
			pads->SetButtonState(0, C::L1, corner[0], ram);
			pads->SetButtonState(0, C::R1, corner[1], ram);
			pads->SetButtonState(0, C::L3, corner[2], ram);
			pads->SetButtonState(0, C::R3, corner[3], ram);
			pads->SetAxisState(0, C::ANALOG_LEFT_X, leftX, ram);
			pads->SetAxisState(0, C::ANALOG_LEFT_Y, leftY, ram);
			pads->SetAxisState(0, C::ANALOG_RIGHT_X, axis(pad.rx), ram);
			pads->SetAxisState(0, C::ANALOG_RIGHT_Y, axis(pad.ry), ram);
		}
		ApplyOptions(ram);
	}
};

//--------------------------------------------------------------- sound

class CSH_Vita : public CSoundHandler
{
public:
	CSH_Vita()
	{
		m_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, GRAIN, 44100, SCE_AUDIO_OUT_MODE_STEREO);
		if(m_port < 0)
		{
			HostLog("[SOUND] port: %08X", m_port);
			return;
		}
		// not on a core of the geometry: both its halves would wait for what comes in between
		SceUID thread = sceKernelCreateThread("sound", ThreadEntry, 0x40, 16 * 1024, 0, g_vif1Split ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_2, nullptr);
		auto self = this;
		if(thread >= 0) sceKernelStartThread(thread, sizeof(self), &self);
	}

	void Reset() override {}
	bool HasFreeBuffers() override { return true; }
	void RecycleBuffers() override {}

	void Write(int16* samples, unsigned int count, unsigned int) override
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		uint32 frames = count / 2;
		m_made += frames;
		if(m_filled + frames > SIZE) return; // the machine is ahead: drop
		for(uint32 i = 0; i < frames; i++)
			memcpy(&m_ring[(m_read + m_filled + i) % SIZE], samples + i * 2, 4);
		m_filled += frames;
	}

	// since the last call, for log.txt: holes, and the part of the time that was filled by stretching
	static void Report(int& holes, int& percent)
	{
		uint32 given = s_given.exchange(0);
		holes = s_holes.exchange(0);
		percent = given ? static_cast<int>(100ull * s_taken.exchange(0) / given) : 0;
	}

private:
	enum
	{
		GRAIN = 1024,
		SIZE = 16384,
	};

	// only for tests: what is heard, to banc/son.raw (44100 Hz, stereo), a third of a second at a time
	static void Keep(const int16* heard)
	{
		static std::vector<int16> kept;
		static SceUID file = sceIoOpen((g_dataDir + "/son.raw").c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
		kept.insert(kept.end(), heard, heard + GRAIN * 2);
		if(kept.size() < 32768) return;
		if(file >= 0) sceIoWrite(file, kept.data(), kept.size() * 2);
		kept.clear();
	}

	static int ThreadEntry(SceSize, void* arg)
	{
		(*static_cast<CSH_Vita**>(arg))->Run();
		return 0;
	}

	void Run()
	{
		static int16 out[2][GRAIN * 2];
		static CStretch stretch;
		CStretchPace pace;
		bool playing = false;
		for(int k = 0;; k ^= 1)
		{
			int held;
			uint32 made;
			{
				std::lock_guard<std::mutex> lock(m_mutex);
				uint32 frames = std::min<uint32>(m_filled, std::min(stretch.Room(), 4096));
				for(uint32 i = 0; i < frames; i++) memcpy(stretch.End() + i * 2, &m_ring[(m_read + i) % SIZE], 4);
				stretch.Added(frames);
				m_read = (m_read + frames) % SIZE;
				m_filled -= frames;
				held = stretch.Held() + m_filled;
				made = m_made, m_made = 0;
			}
			// after a hole, wait for some advance instead of crackling
			if(!playing && held >= CStretchPace::TARGET) playing = true, pace.Restart(held), made = GRAIN * pace.Pace();
			float speed = playing ? pace.Next(made, GRAIN, held) : 1;
			if(!g_options.stretch) speed = 1;
			for(int half = 0; half < 2; half++)
			{
				int16* to = out[k] + half * CStretch::HOP * 2;
				if(playing && stretch.Ready())
				{
					stretch.Pull(to, speed);
					s_taken += CStretch::HOP * speed;
				}
				else
				{
					stretch.Fade(to);
					if(playing) s_holes++;
					playing = false;
				}
			}
			s_given += GRAIN;
			sceAudioOutOutput(m_port, out[k]);
			if(g_soundFile) Keep(out[k]);
		}
	}

	static inline std::atomic<uint32> s_given{0}, s_taken{0}, s_holes{0};
	int m_port = -1;
	std::mutex m_mutex;
	uint32 m_ring[SIZE];
	uint32 m_read = 0, m_filled = 0, m_made = 0;
};

// Voices of the game's sound library (48, at 0x61B588), and the hero's speech: a scene that comes after a
// loading screen waits for the end of it (0x12A874).
static void LogSound(const uint8* ram)
{
	{
		static uint32 before[4];
		uint32 now[4], all = 0;
		for(int i = 0; i < 4; i++) now[i] = g_hostVideoMade[i] - before[i], before[i] += now[i], all += i ? now[i] : 0;
		if(all) HostLog("[STAT] film: %u pictures, %u macroblocks: %u %% by the main thread, %u and %u %% by the others", now[0], all, now[1] * 100 / all, now[2] * 100 / all, now[3] * 100 / all);
	}
	auto rd = [ram](uint32 a) { uint32 v; memcpy(&v, ram + (a & (PS2::EE_RAM_SIZE - 4)), 4); return v; };
	int holes, percent, voices = 0;
	CSH_Vita::Report(holes, percent);
	if(rd(0x6086A4) != 0x668A98) return; // not the game yet
	for(int i = 0; i < 48; i++) voices += ram[0x61B588 + 168 * i + 132] != 0;
	uint32 world = rd(0x5E2A90), hero = world ? rd(world + 456) : 0, body = hero ? rd(hero + 144) : 0, speech = body ? rd(body + 56) : 0;
	float time = 0;
	bool speaks = speech && (rd(speech + 60) & 0xFF);
	if(speaks) { uint32 v = rd(speech + 52); memcpy(&time, &v, 4); }
	{
		auto& p = Gxm::g_pacing;
		HostLog("[STAT] screen: %u images, %u with their time; %u late (by %u refreshes in all), waited %.1f ms each, %u times one refresh sooner; its count went round %u times", p.images, p.paced, p.late, p.lateBy, p.held * 16.683f / std::max(1u, p.images), p.sooner, p.rounds);
		const auto rounds = p.rounds;
		p = {}, p.rounds = rounds;
	}
	HostLog("[STAT] sound: made at %d %% of the speed, %d holes, %d voices in use | hero speaking: %s %.1f s", percent, holes, voices, speaks ? "yes" : "no", time);
}

//--------------------------------------------------------------- start

int HostPrecompile(CPS2VM&, const char*);

static READER FileReader(SceUID file)
{
	return [file](uint64_t at, void* out, uint32_t length) { return sceIoPread(file, out, length, at) == static_cast<int>(length); };
}

// The disc of the game; and where the English voices are: voix-anglaises.bin, or the American disc, in the same folder or in us/
static std::string FindDisc(std::string& voices)
{
	std::string found;
	for(const std::string folder : {DATA_DIR "/", DATA_DIR "/us/"})
	{
		SceUID dir = sceIoDopen(folder.c_str());
		SceIoDirent entry = {};
		while(dir >= 0 && sceIoDread(dir, &entry) > 0)
		{
			std::string name = entry.d_name, ext = name.size() > 4 ? name.substr(name.size() - 4) : "";
			std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
			memset(&entry, 0, sizeof(entry));
			if(name[0] == '.') continue;
			bool american = name == "voix-anglaises.bin";
			if(!american && ext != ".iso" && ext != ".chd" && ext != ".cso") continue;
			if(ext == ".iso")
			{
				SceUID file = sceIoOpen((folder + name).c_str(), SCE_O_RDONLY, 0);
				uint64_t at, size;
				american = file >= 0 && FindOnDisc(FileReader(file), "SLUS_207.76", at, size);
				if(file >= 0) sceIoClose(file);
			}
			if(!american) { if(folder == DATA_DIR "/") found = folder + name; }
			else if(voices.empty() || ext == ".bin") voices = folder + name;
		}
		if(dir >= 0) sceIoDclose(dir);
	}
	return found;
}

static std::vector<DISC_PIECE> FindVoices(const std::string& disc, const std::string& voices)
{
	std::vector<DISC_PIECE> pieces;
	if(disc.empty() || voices.empty()) return pieces;
	SceUID a = sceIoOpen(disc.c_str(), SCE_O_RDONLY, 0), b = sceIoOpen(voices.c_str(), SCE_O_RDONLY, 0);
	std::string why = "cannot be opened";
	if(a >= 0 && b >= 0) pieces = EnglishVoices(FileReader(a), FileReader(b), sceIoLseek(b, 0, SCE_SEEK_END), why);
	if(a >= 0) sceIoClose(a);
	if(b >= 0) sceIoClose(b);
	if(pieces.empty()) HostLog("[HOST] English voices, %s: %s", voices.c_str(), why.c_str());
	else HostLog("[HOST] English voices: %s, %u pieces", voices.c_str(), static_cast<unsigned>(pieces.size()));
	return pieces;
}

int main()
{
	ClockStart();
	sceIoMkdir("ux0:data", 0777);
	sceIoMkdir(DATA_DIR, 0777);
	BenchLoad();
	auto file = [](const char* name) { return g_dataDir + "/" + name; };
	sceIoRemove(file("log-precedent.txt").c_str()); // rename does not replace
	sceIoRename(file("log.txt").c_str(), file("log-precedent.txt").c_str());
	g_log = sceIoOpen(file("log.txt").c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	freopen(file("stderr.txt").c_str(), "w", stderr);
	setvbuf(stderr, nullptr, _IOFBF, 8192); // a line now and then from the EE's thread: not to the card each time

	scePowerSetArmClockFrequency(444);
	scePowerSetBusClockFrequency(222);
	scePowerSetGpuClockFrequency(222);
	scePowerSetGpuXbarClockFrequency(166);
	sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
	sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);

	ScreenOpen();
	Say(0xFFFFFFFF, "Spider-Man 2, version 1.1");
	HostLog("[HOST] main at %p", reinterpret_cast<void*>(&LoadOptions));
	HostLog("[HOST] clocks: cpu %d, bus %d, gpu %d", scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency());
	std::string voices;
	auto disc = FindDisc(voices);
	auto pieces = FindVoices(disc, voices);
	if(!pieces.empty()) Menu::English();
	LoadOptions();
	if(g_hostVoices == ENGLISH && pieces.empty()) g_hostVoices = g_hostTexts == GERMAN || g_hostTexts == SPANISH ? g_hostTexts : FRENCH;
	if(g_hostVoices == ENGLISH) DiscPieces(voices.c_str(), pieces);
	HostLog("[HOST] languages: texts %d, voices %d", g_hostTexts, g_hostVoices);

	SceIoStat st;
	if(!g_bench.on && sceIoGetstat("ur0:data/libshacccg.suprx", &st) < 0)
	{
		Say(0xFF6060FF, "ur0:data/libshacccg.suprx est introuvable.");
		Say(0xFF6060FF, "C'est le compilateur de shaders du systeme : ShaRKF00D l'installe.");
		Stop();
	}
	if(disc.empty())
	{
		Say(0xFF6060FF, "Image du disque introuvable.");
		Say(0xFF6060FF, "Copier l'ISO de son propre jeu (PAL, SLES-52372) dans");
		Say(0xFF6060FF, DATA_DIR "/");
		Stop();
	}
	Say(0xFF60E060, "Disque : %s", disc.c_str());
	if(!pieces.empty()) Say(0xFF60E060, "Voix anglaises : %s", voices.c_str());
	else if(!voices.empty()) Say(0xFF60C0FF, "Voix anglaises inutilisables : %s (voir log.txt)", voices.c_str());
	if(!VitaCodeArena::Init(16 * 1024 * 1024) && !VitaCodeArena::Init(8 * 1024 * 1024))
	{
		Say(0xFF6060FF, "Pas de memoire pour le code genere (voir log.txt).");
		Say(0xFF6060FF, "HENkaku : activer les homebrews non securises.");
		Stop();
	}
	HostMemoryTest();
	if(g_bench.on) ProfileCalls();
	HostBlockLoad();
	Say(0xFFFFFFFF, "Demarrage (la premiere fois, compilation des shaders)...");

	try
	{
		CAppConfig::GetInstance().RegisterPreferenceInteger(PREF_AUDIO_SPUBLOCKCOUNT, 22);
		auto vm = new CPS2VM();
		CAppConfig::GetInstance().SetPreferencePath(PREF_PS2_CDROM0_PATH, fs::path(disc));
		CAppConfig::GetInstance().SetPreferenceBoolean(PREF_PS2_LIMIT_FRAMERATE, g_options.limit != 0);
		vm->Initialize();
		HostLog("[HOST] machine created");
		vm->CreatePadHandler([]() { return new CPH_Vita(); });
		vm->CreateSoundHandler([]() { return new CSH_Vita(); });
		vm->CreateGSHandler(CGSH_Gxm::GetFactoryFunction());
		auto gs = static_cast<CGSH_Gxm*>(vm->GetGSHandler());
		if(!gs->IsReady())
		{
			Say(0xFF6060FF, "Le moteur graphique n'a pas demarre (voir log.txt).");
			Stop();
		}
		vm->ReloadFrameRateLimit();
		vm->Reset();
		g_hostEeRam = vm->m_ee->m_ram; g_hostEeSpr = vm->m_ee->m_spr;
		if(sceIoGetstat(DATA_DIR "/blocs.bin", &st) >= 0)
		{
			// making of the package, on the computer
			HostPrecompile(*vm, DATA_DIR "/blocs.bin");
			sceKernelExitProcess(0);
		}
		ImagesStart(reinterpret_cast<const volatile uint32*>(&vm->m_ee->m_EE.m_State.nGPR[29].nV0));
		vm->m_ee->m_os->BootFromCDROM();
		LanguagesStart(vm->m_ee->m_ram, g_hostTexts, g_hostVoices);
		HostLog("[HOST] booting");
		LogLater();
		vm->Resume();
		// a state saved by the same Play! on a computer can stand in for the menus
		const std::string state = file("depart.zip");
		if(g_bench.on) vm->Pause(); // the first vertical blank after it is always the same one
		if(sceIoGetstat(state.c_str(), &st) >= 0) HostLog("[HOST] state %s: %s", state.c_str(), vm->LoadState(state).get() ? "loaded" : "FAILED");
		g_benchThreads = g_zoneThread, g_benchWatch = sceKernelGetThreadId();
		g_bench.from = static_cast<uint32>(sm2_ctr[SM2_VBLANKS]), g_bench.running = true;
		if(g_bench.on) g_hostListAsked = [](uint32 time) { BenchPace(PACE_ASKED, time); };
		if(g_bench.on) vm->Resume();

		uint64 last = sceKernelGetProcessTimeWide(), vblanks = 0, busy = 0;
		uint32 zones[HOST_THREADS][EMU_ZONES] = {};
		// above the threads that work, on the core that has the most time left
		sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), g_vif1Split ? SCE_KERNEL_CPU_MASK_USER_1 : SCE_KERNEL_CPU_MASK_USER_2);
		sceKernelChangeThreadPriority(sceKernelGetThreadId(), 0x60);
		int fixedAt = 0; // marks of the bench seen so far
		for(int second = 0;; second++)
		{
			// the screen must not go dark while playing with the sticks only
			sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_AUTO_SUSPEND);
			sceKernelPowerTick(SCE_KERNEL_POWER_TICK_DISABLE_OLED_OFF);
			for(uint64 end = sceKernelGetProcessTimeWide() + 1000000; sceKernelGetProcessTimeWide() < end;)
			{
				sceKernelDelayThread(g_hostTrace ? 100000 : g_watchUs);
				for(int i = 0; i < HOST_THREADS; i++) zones[i][g_hostZone[i].zone]++;
				ImagesTick(*gs);
				if(g_bench.last && fixedAt != g_bench.marked)
				{
					fixedAt = g_bench.marked;
					if(fixedAt == 1) ImagesReset(), ProfileStart(g_zoneThread);
					if(fixedAt == 2) break;
				}
			}
			ClockKeep();
			WatchForHang(*vm);
			Alternate(second);
			if(g_bench.last)
			{
				if(g_bench.marked == 2 || second > g_bench.skip + g_bench.seconds) // too slow, or stuck
				{
					ProfileEnd();
					ImagesLog(gs->FetchStats());
					if(g_bench.marked == 2) BenchReport();
					g_bench.last = 0, g_bench.skip = 1, g_bench.seconds = second - 1;
				}
			}
			if(g_bench.on && !g_bench.last)
			{
				if(second + 1 == g_bench.skip) ImagesReset(), ProfileStart(g_zoneThread);
				if(second + 1 == g_bench.skip + g_bench.seconds)
				{
					ProfileEnd();
					ImagesLog(gs->FetchStats());
					HostLog("[BENCH] measured: %d s after %d s, cpu %d MHz, bus %d, gpu %d, crossbar %d, battery %d %%, %s", g_bench.seconds, g_bench.skip, scePowerGetArmClockFrequency(), scePowerGetBusClockFrequency(), scePowerGetGpuClockFrequency(), scePowerGetGpuXbarClockFrequency(), scePowerGetBatteryLifePercent(), scePowerIsPowerOnline() ? "plugged in" : "on battery");
				}
				bool more = second + 1 < g_bench.skip + g_bench.seconds;
				for(int photo : g_bench.photos)
				{
					if(photo == second + 1) BenchPhoto(photo);
					more |= photo > second + 1;
				}
				if(!more)
				{
					BenchPaceSave();
					HostLog("[BENCH] end");
					LogFlush();
					fflush(stderr);
					// leaving with all the threads at work makes a crash dump: the computer closes the application
					vm->Pause();
					for(int n = 0; n < 60; n++) sceKernelDelayThread(1000000);
					sceKernelExitProcess(0);
				}
			}
			if(second % 5 != 4) continue;
			HostBlockFlush();
			uint64 now = sceKernelGetProcessTimeWide();
			double t = (now - last) / 1e6;
			auto s = gs->FetchStats();
			uint64 v = sm2_ctr[SM2_VBLANKS], b = sm2_ctr[SM2_EE_BUSY];
			if(g_hostCityOff) HostLog("[STAT] WITHOUT the city these 5 s:");
			HostLog("[STAT] speed %.1f vblank/s, %.1f images/s, EE %.1f M/s | per image: %u draws, %u scenes, %u vertices, "
			        "%u conversions | in all: %u textures (%u KB), %u waits (%u targets, %u ring), %u uploads (%u unchanged, %u known, %u late, %u of films), %u KB stored | code %u KB (%u blocks cached, %u compiled), pc %08X",
			        (v - vblanks) / t, s.presents / t, (b - busy) / t / 1e6, s.draws / std::max(1u, s.presents), s.scenes / std::max(1u, s.presents),
			        s.vertices / std::max(1u, s.presents), s.conversions / std::max(1u, s.presents), s.texUploads, s.texBytes / 1024, s.waits, s.waitsTarget, s.waitsRing,
			        s.uploads, s.uploadsSame, s.uploadsKnown, s.uploadsLate, s.uploadsFilm, s.storedBytes / 1024,
			        static_cast<unsigned>(VitaCodeArena::GetUsed() / 1024), HostBlockStats().found, HostBlockStats().added, static_cast<unsigned>(vm->m_ee->m_EE.m_State.nPC));
			HostLog("[STAT] textures unpacked by the game: per image %u blocks (%u kept for later), %u textures seen before | palettes: %u loads, %u read | kept as sent: %u textures (%u KB) in %u places", s.conversions / std::max(1u, s.presents), s.conversionsKept / std::max(1u, s.presents), s.texturesKept / std::max(1u, s.presents), s.paletteLoads / std::max(1u, s.presents), s.paletteReads / std::max(1u, s.presents), s.contents, s.contentBytes / 1024, s.records);
			if(s.stripVertices || s.areasShort) HostLog("[STAT] strips: %u %% of the vertices read in place, %u strips copied (%u flat, %u with UV, %u converted), %u times no room, %u of the draws like one before | lists of triangles of the models: %u there already, %u kept, %u new, %u areas taken back | palettes sent %u, no room %u | old depth read for %u scenes, not for %u", static_cast<unsigned>(s.stripVertices * 100ull / std::max(1u, s.vertices)), s.stripsCopied, s.stripsFlat, s.stripsUv, s.stripsConverted, s.areasShort, s.drawsSame, s.listsReady, s.listsMade, s.listsNew, s.listAreas, s.palettesSent, s.palettesOut, std::exchange(g_hostDepthLoads[0], 0), std::exchange(g_hostDepthLoads[1], 0));
			if(s.meshes || s.meshesCopied || g_hostMeshPause)
			{
				extern std::string HostModelReport();
				HostLog("[STAT] buildings by the GPU%s: per image %u strips (%u of people), %u vertices, %u draws | %u done by the CPU | in all: %s", g_hostMeshPause ? " (OFF these 5 s, to compare)" : "", s.meshes / std::max(1u, s.presents), s.people / std::max(1u, s.presents), s.meshVertices / std::max(1u, s.presents), s.meshDraws / std::max(1u, s.presents), s.meshesCopied, HostModelReport().c_str());
			}
			ImagesLog(s);
			if(!g_alternate && !g_cityNever) g_hostCityOff = g_measure && second / 5 % 6 == 4; // five seconds in thirty
			if(!g_alternate) g_hostMeshPause = g_compare && g_hostMeshes == 1 && second / 5 % 6 == 1;
			HostLog("[STAT] longest time without a new image: %u ms", static_cast<unsigned>(g_hostLongestGap / 1000));
			g_hostLongestGap = 0;
			HostLog("[STAT] log: a thread spent %u us in it at most, the card took %u ms at most", static_cast<unsigned>(g_hostLogWait.exchange(0)), static_cast<unsigned>(g_logSlowest / 1000));
			g_logSlowest = 0;
			auto d = g_discStats;
			g_discStats = DISC_STATS(); // a read lost now and then does not matter
			HostLog("[STAT] disc: %.1f %% of the time (%u reads, %u KB, and %u read ahead, for %u KB asked, %.1f ms at most), %u read as soon as asked, %u KB of English voices",
			        d.time / t / 1e4, static_cast<unsigned>(d.reads), static_cast<unsigned>(d.bytes / 1024), static_cast<unsigned>(d.ahead),
			        static_cast<unsigned>(d.asked / 1024), d.longest / 1e3, static_cast<unsigned>(d.soon), static_cast<unsigned>(d.voices / 1024));
			LogSound(vm->m_ee->m_ram);
			SettingsLog(vm->m_ee->m_ram); WebsLog(); AnimsLog();
			LogZones(zones, t, *vm, *gs);
			memset(zones, 0, sizeof(zones));
			last = now, vblanks = v, busy = b;
		}
	}
	catch(const std::exception& e)
	{
		Say(0xFF6060FF, "Erreur : %s", e.what());
		Stop();
	}
}
