// Runs the Vita executable itself (sm2vita.elf: ARM code of the host, of
// Play!'s JIT, of the translated EE and of the VU1 programs) on the Mac, in
// Unicorn, with this project's own stand-ins for the system calls it uses and
// the software GXM of ../maccheck. Finds crashes, missing cache syncs, stack
// overflows and wrong system calls before the console does. Not a timing model.
//   sim <elf> <symbols (nm)> <root dir: ux0/ ur0/> <out dir> <script> [seconds]
#include <unicorn/unicorn.h>
#include <capstone/capstone.h>
#include <psp2/gxm.h>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <fcntl.h>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unordered_map>
#include <unistd.h>
#include <vector>
#include "real_gxm.h"
#ifdef __linux__ // arc4random_buf is only in recent versions of glibc
#include <sys/random.h>
static void RandomBytes(void* to, size_t n) { for(size_t i = 0; i < n;) { auto r = getrandom(static_cast<char*>(to) + i, n - i, 0); if(r > 0) i += r; } }
#else
static void RandomBytes(void* to, size_t n) { arc4random_buf(to, n); }
#endif
void MarkPicture(const uint32_t* p); // fakegxm.cpp // enumerator values of the SDK, generated from its header

typedef uint32_t u32;
typedef uint64_t u64;
static uc_engine* uc;
static uint8_t* mem; // the guest's 4 GB, address = offset
static std::string g_root, g_out;
extern std::mutex g_screenMutex;
extern std::vector<uint32_t> g_screen;
static u32* g_screenAt = nullptr;

template <typename T> static T& at(u32 a) { return *reinterpret_cast<T*>(mem + a); }
static const char* str(u32 a) { return a ? reinterpret_cast<const char*>(mem + a) : "(null)"; }
static u32 reg(int r) { u32 v = 0; uc_reg_read(uc, r, &v); return v; }
static void set(int r, u32 v) { uc_reg_write(uc, r, &v); }
static const int g_regs[13] = {UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_R8, UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_R11, UC_ARM_REG_R12};
static u32 arg(int i) { return i < 4 ? reg(g_regs[i]) : at<u32>(reg(UC_ARM_REG_SP) + (i - 4) * 4); }
static float farg(int i) { u32 v = arg(i); float f; memcpy(&f, &v, 4); return f; }
static u64 now()
{
	static auto t0 = std::chrono::steady_clock::now();
	return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
}
#define R(v) set(UC_ARM_REG_R0, static_cast<u32>(v))
static void Ret64(u64 v) { set(UC_ARM_REG_R0, static_cast<u32>(v)), set(UC_ARM_REG_R1, v >> 32); }

//------------------------------------------------------------ symbols
static std::map<u32, std::string> g_sym;
static std::map<std::string, u32> g_addr;
static u32 g_textLo, g_textHi;
static std::string where(u32 pc)
{
	char b[420];
	auto it = g_sym.upper_bound(pc & ~1u);
	if(pc < g_textLo || pc >= g_textHi || it == g_sym.begin()) return snprintf(b, sizeof(b), "%08X", pc), b;
	--it;
	snprintf(b, sizeof(b), "%08X %.300s+%X", pc, it->second.c_str(), (pc & ~1u) - it->first);
	return b;
}
static std::string caller() { return where(reg(UC_ARM_REG_LR)); }

//------------------------------------------------------------ threads
struct Thread
{
	u32 id, entry, stack, stackSize, tls, priority, affinity;
	std::string name;
	uc_context* ctx = nullptr;
	bool started = false, dead = false;
	std::function<bool(u32&)> wait; // blocked until it returns true, with the result
	u64 deadline = 0;
	u32 exitCode = 0;
};
static std::map<u32, Thread*> g_threads;
static Thread* g_cur;
static u32 newId() { static u32 n = 0x40010001; return n += 2; }

static void MapRange(u32 a, u32 size, int prot)
{
	auto r = uc_mem_map_ptr(uc, a, (size + 0xFFF) & ~0xFFFu, prot, mem + a);
	if(!r) return;
	fprintf(stderr, "[SIM] map %08X+%X: %s\n", a, size, uc_strerror(r));
	exit(1);
}
static const int RW = UC_PROT_READ | UC_PROT_WRITE, RX = UC_PROT_READ | UC_PROT_EXEC;
static Thread* NewThread(const char* name, u32 entry, u32 stackSize)
{
	static u32 stackTop = 0xA0000000, tls = 0x98000000;
	auto t = new Thread{};
	t->id = newId(), t->name = name, t->entry = entry;
	t->stackSize = (stackSize + 0xFFF) & ~0xFFFu;
	t->stack = stackTop;
	stackTop += t->stackSize + 0x10000; // unmapped between stacks
	MapRange(t->stack, t->stackSize, RW);
	memset(mem + t->stack, 0xCC, t->stackSize);
	t->tls = tls, tls += 0x1000;
	MapRange(t->tls, 0x1000, RW);
	uc_context_alloc(uc, &t->ctx);
	g_threads[t->id] = t;
	return t;
}
static const u32 EXIT_ADDR = 0x97000000; // svc: thread returned
static void StartThread(Thread* t, u32 r0, u32 r1, bool copy)
{
	uc_context* saved;
	uc_context_alloc(uc, &saved);
	uc_context_save(uc, saved);
	for(int r : g_regs) set(r, 0xDEAD0000 | r);
	set(UC_ARM_REG_FPSCR, 0);
	u32 sp = t->stack + t->stackSize - 64;
	if(copy && r0 && r1) // the arguments are copied to the new thread's stack
	{
		sp = (sp - r0) & ~7u;
		memmove(mem + sp, mem + r1, r0);
		r1 = sp;
	}
	set(UC_ARM_REG_CPSR, 0x10 | (t->entry & 1 ? 0x20 : 0)); // user mode
	set(UC_ARM_REG_R0, r0), set(UC_ARM_REG_R1, r1), set(UC_ARM_REG_SP, sp & ~7u), set(UC_ARM_REG_LR, EXIT_ADDR);
	set(UC_ARM_REG_PC, t->entry);
	uc_context_save(uc, t->ctx);
	uc_context_restore(uc, saved);
	uc_context_free(saved);
	t->started = true, t->dead = false, t->wait = nullptr;
}
static void Block(std::function<bool(u32&)> f, u32 timeoutPtr = 0)
{
	u32 r = 0;
	if(f(r)) return R(r);
	g_cur->wait = f;
	g_cur->deadline = timeoutPtr ? now() + at<u32>(timeoutPtr) : 0;
	uc_emu_stop(uc);
}
static void Sleep(u64 us)
{
	u64 end = now() + us;
	Block([end](u32& r) { r = 0; return now() >= end; });
}
static u32 StackUsed(Thread* t)
{
	u32 n = 0;
	while(n < t->stackSize && mem[t->stack + n] == 0xCC) n++;
	return t->stackSize - n;
}
static void Backtrace(Thread* t)
{
	fprintf(stderr, "  thread %s, stack %u of %u KB used\n  pc %s\n  lr %s\n", t->name.c_str(), StackUsed(t) / 1024, t->stackSize / 1024, where(reg(UC_ARM_REG_PC)).c_str(), caller().c_str());
	for(int i = 0; i < 13; i++) fprintf(stderr, "  r%d=%08X%s", i, reg(g_regs[i]), i % 7 == 6 ? "\n" : "");
	u32 sp = reg(UC_ARM_REG_SP);
	fprintf(stderr, "  sp=%08X\n", sp);
	int n = 0;
	for(u32 a = sp & ~3u; a < t->stack + t->stackSize && a >= t->stack && n < 14; a += 4)
	{
		u32 v = at<u32>(a), p = v & ~1u;
		// return addresses: just after a call
		if((v & 1) && v > g_textLo + 8 && v < g_textHi && ((at<uint16_t>(p - 4) & 0xF800) == 0xF000 || (at<uint16_t>(p - 2) & 0xFF80) == 0x4780))
			fprintf(stderr, "    from %s\n", where(v).c_str()), n++;
	}
	fflush(stderr);
}

//------------------------------------------------------------ memory blocks
struct MemBlock { u32 base, size, type; };
static std::map<u32, MemBlock> g_blocks;
static u32 g_ramUsed, g_cdramUsed;
static const u32 RAM_BUDGET = 365u << 20, CDRAM_BUDGET = 112u << 20, CDRAM = 0x09408060, VM = 1;
static u32 g_vmBase, g_vmSize, g_vmWriter; // thread that may write code
static bool g_vmLocked = true;
static std::vector<uint8_t> g_vmSynced; // what the instruction cache may see
static u32 g_imageEnd; // the program with counters goes past 86000000
static u32 AllocBlock(const char* name, u32 type, u32 size)
{
	static u32 ram = std::max(0x86000000u, (g_imageEnd + 0x1FFFFF) & ~0xFFFFFu), cdram = 0x60000000, vm = 0xE0000000;
	u32 align = type == CDRAM ? 0x40000 : 0x1000;
	if(size & (align - 1)) return fprintf(stderr, "[SIM] block %s: size %X not a multiple of %X\n", name, size, align), 0x80024B05;
	u32 &used = type == CDRAM ? g_cdramUsed : g_ramUsed, budget = type == CDRAM ? CDRAM_BUDGET : RAM_BUDGET;
	fprintf(stderr, "[SIM] block %-12s type %08X %7u KB, total %s %u of %u MB\n", name, type, size / 1024, type == CDRAM ? "CDRAM" : "RAM", (used + size) >> 20, budget >> 20);
	if(used + size > budget) return type == CDRAM ? 0x80024309 : 0x80024302;
	used += size;
	u32& next = type == VM ? vm : type == CDRAM ? cdram : ram;
	u32 base = next;
	next += ((size + 0xFFFFF) & ~0xFFFFFu) + 0x100000;
	MapRange(base, size, type == VM ? UC_PROT_READ | UC_PROT_EXEC : RW);
	extern uint8_t g_uncached[1 << 20];
	if(type != VM && (type & 0xF000) == 0x8000) memset(g_uncached + (base >> 12), 1, size >> 12);
	if(type == VM) g_vmBase = base, g_vmSize = size, g_vmSynced.assign(size, 0);
	u32 id = newId();
	g_blocks[id] = {base, size, type};
	return id;
}

//------------------------------------------------------------ objects
struct Sema { int count, max; };
struct Mutex { u32 owner = 0; int count = 0; u32 attr = 0; };
static std::map<u32, Sema> g_semas;
static std::map<u32, Mutex> g_mutexes, g_lw;
static std::map<u32, u32> g_flags;
static void Lock(std::map<u32, Mutex>& m, u32 id, int n, u32 timeout)
{
	if(!m.count(id)) return fprintf(stderr, "[SIM] lock of unknown mutex %08X from %s\n", id, caller().c_str()), R(0x80028001);
	u32 me = g_cur->id;
	Block([&m, id, n, me](u32& r) {
		auto& x = m[id];
		if(x.count && x.owner != me) return false;
		if(x.count && !(x.attr & 2)) return r = 0x800281C4, true; // not recursive
		x.owner = me, x.count += n, r = 0;
		return true;
	}, timeout);
}
static u32 Unlock(std::map<u32, Mutex>& m, u32 id, int n)
{
	auto it = m.find(id);
	if(it == m.end()) return 0x80028001;
	auto& x = it->second;
	if(x.owner != g_cur->id || x.count < n) return 0x800281C3;
	x.count -= n;
	return 0;
}

//------------------------------------------------------------ files
static std::string HostPath(const char* p)
{
	std::string s = p;
	auto c = s.find(':');
	if(c == std::string::npos) return fprintf(stderr, "[SIM] path without device: %s, from %s\n", p, caller().c_str()), g_root + "/none/" + s;
	std::string rest = s.substr(c + 1);
	while(!rest.empty() && rest[0] == '/') rest.erase(0, 1);
	return g_root + "/" + s.substr(0, c) + "/" + rest;
}
// SM2_FILES=1: the save files' calls, with the answer the host gives
static void TraceFile(const char* what)
{
	static const bool on = getenv("SM2_FILES");
	if(!on) return;
	const char* p = str(arg(0));
	if(strstr(p, "/shaders/") || strstr(p, "vu1-")) return;
	struct stat s;
	fprintf(stderr, "[FILE] %s '%s' %X: %s\n", what, p, arg(1), stat(HostPath(p).c_str(), &s) ? "does not exist" : S_ISDIR(s.st_mode) ? "folder" : "file");
}
struct File { int fd; DIR* dir; std::string path; };
static std::map<u32, File> g_files;
static u32 Err() { return 0x80010000 | errno; }
static void PutTime(u32 a, time_t t)
{
	tm g;
	gmtime_r(&t, &g);
	const int v[6] = {g.tm_year + 1900, g.tm_mon + 1, g.tm_mday, g.tm_hour, g.tm_min, g.tm_sec};
	for(int i = 0; i < 6; i++) at<uint16_t>(a + i * 2) = v[i];
	at<u32>(a + 12) = 0;
}
static time_t GetTime(u32 a)
{
	auto v = &at<uint16_t>(a);
	tm g = {};
	g.tm_year = v[0] - 1900, g.tm_mon = v[1] - 1, g.tm_mday = v[2], g.tm_hour = v[3], g.tm_min = v[4], g.tm_sec = v[5];
	return timegm(&g);
}
static void PutStat(u32 a, const struct stat& s)
{
	memset(mem + a, 0, 88);
	at<u32>(a) = (S_ISDIR(s.st_mode) ? 0x1000 : 0x2000) | 0x1B6;
	at<u64>(a + 8) = s.st_size;
	for(int i = 16; i <= 48; i += 16) PutTime(a + i, s.st_mtime);
}
static File* GetFile()
{
	auto it = g_files.find(arg(0));
	if(it == g_files.end()) return R(0x80010009), nullptr;
	return &it->second;
}

//------------------------------------------------------------ GXM bridge
static const u32 GX = 0x96000000; // the bridge's own objects
enum { GX_PARAMS = 0, GX_VU = 0x1000, GX_FU = 0x2000, GX_NOTIF = 0x3000, GX_CTX = 0x4000, GX_PATCH = 0x5000, GX_CB = 0x6000, GX_SYNC = 0x7000 };
static const u32 SHADER_MAGIC = 0x4D495347;
static std::map<u32, SceGxmProgram*> g_programs;
static std::vector<SceGxmFragmentProgram*> g_fps;
static std::vector<SceGxmVertexProgram*> g_vps;
static std::vector<SceGxmRenderTarget*> g_rts;
static u32 g_dqCallback, g_dqMax;
static Thread* g_dqThread;
static std::deque<uint64_t> g_dq;
static bool g_dqRunning;
static std::map<u32, u32> g_gpuMapped;
static void NeedGpu(u32 a, const char* what)
{
	static int said = 0;
	auto it = g_gpuMapped.upper_bound(a);
	if(it != g_gpuMapped.begin() && (--it, a < it->first + it->second)) return;
	if(said++ < 20) fprintf(stderr, "[SIM] GPU PAGE FAULT to come: %s at %08X is not mapped, from %s\n", what, a, caller().c_str());
}
static SceGxmProgram* Program(u32 a)
{
	auto& p = g_programs[a];
	if(!p) p = new SceGxmProgram{};
	p->kind = at<u32>(a + 4), p->key = at<u32>(a + 8);
	return p;
}
static SceGxmTexture Tex(u32 a)
{
	auto w = &at<u32>(a);
	SceGxmTexture t = {};
	t.data = mem + w[0], t.palette = w[1] ? reinterpret_cast<u32*>(mem + w[1]) : nullptr;
	t.w = w[2] & 0xFFF, t.h = w[2] >> 12 & 0xFFF, t.format = w[2] >> 25 & 1 ? SCE_GXM_TEXTURE_FORMAT_F32_R : w[2] >> 24 & 1 ? SCE_GXM_TEXTURE_FORMAT_P8_ABGR : SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR;
	t.u = w[3] & 1 ? SCE_GXM_TEXTURE_ADDR_CLAMP : SCE_GXM_TEXTURE_ADDR_REPEAT, t.v = w[3] & 2 ? SCE_GXM_TEXTURE_ADDR_CLAMP : SCE_GXM_TEXTURE_ADDR_REPEAT;
	t.mag = w[3] & 4 ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT, t.min = w[3] & 8 ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT;
	return t;
}
static SceGxmNotification* Notif(u32 a, SceGxmNotification& n)
{
	if(!a) return nullptr;
	n.address = &at<volatile unsigned>(at<u32>(a)), n.value = at<u32>(a + 4);
	return &n;
}

struct Import { std::string name; std::function<void()> f; };
static std::vector<Import> g_imports;
static std::map<std::string, std::function<void()>> F;

static void Printf(u32 fmt, int first)
{
	std::string s;
	for(const char* p = str(fmt); *p; p++)
	{
		if(*p != '%' || !p[1]) { s += *p; continue; }
		std::string spec = "%";
		while(p[1] && strchr("0123456789.-+ #lhz", p[1])) { if(*++p != 'l' && *p != 'z') spec += *p; }
		char c = *++p, b[512];
		spec += c;
		if(c == 's') snprintf(b, sizeof(b), spec.c_str(), str(arg(first++)));
		else snprintf(b, sizeof(b), spec.c_str(), arg(first++));
		s += b;
	}
	fprintf(stderr, "[CLIB] %s", s.c_str());
}

static void Define()
{
	auto zero = [] { R(0); };
	for(auto n : {"sceCtrlSetSamplingMode", "sceTouchSetSamplingState", "scePowerSetArmClockFrequency", "scePowerSetBusClockFrequency", "scePowerSetGpuClockFrequency", "scePowerSetGpuXbarClockFrequency", "sceKernelPowerTick", "sceIoDevctl",
	              "sceShaccCgSetDefaultAllocator", "sceGxmSetCullMode", "sceGxmColorSurfaceSetScaleMode", "sceGxmPadHeartbeat", "sceGxmDisplayQueueFinish", "sceGxmDepthStencilSurfaceSetForceLoadMode", "sceGxmDepthStencilSurfaceSetForceStoreMode", "sceKernelDeleteThread"})
		F[n] = zero;
	F["scePowerGetArmClockFrequency"] = [] { R(444); };
	F["scePowerGetBusClockFrequency"] = F["scePowerGetGpuClockFrequency"] = [] { R(222); };
	F["sceClibPrintf"] = [] { Printf(arg(0), 1); };
	F["sceClibMemcpy"] = [] { memcpy(mem + arg(0), mem + arg(1), arg(2)); };
	// threads
	F["sceKernelCreateThread"] = [] {
		auto t = NewThread(str(arg(0)), arg(1), arg(3));
		t->priority = arg(2), t->affinity = arg(5);
		fprintf(stderr, "[SIM] thread %s: entry %s, stack %u KB\n", t->name.c_str(), where(t->entry).c_str(), t->stackSize / 1024);
		R(t->id);
	};
	F["sceKernelStartThread"] = [] { StartThread(g_threads.at(arg(0)), arg(1), arg(2), true); R(0); };
	F["sceKernelExitThread"] = F["sceKernelExitDeleteThread"] = F["<return>"] = [] {
		g_cur->dead = true, g_cur->exitCode = arg(0);
		if(g_cur != g_dqThread) fprintf(stderr, "[SIM] thread %s ended (%08X), stack used %u of %u KB\n", g_cur->name.c_str(), arg(0), StackUsed(g_cur) / 1024, g_cur->stackSize / 1024);
		uc_emu_stop(uc);
	};
	F["sceKernelGetThreadId"] = [] { R(g_cur->id); };
	F["sceKernelGetProcessId"] = [] { R(0x1234); };
	F["sceKernelGetThreadInfo"] = [] {
		auto it = g_threads.find(arg(0) ? arg(0) : g_cur->id);
		if(it == g_threads.end()) return R(0x80028001);
		auto t = it->second;
		u32 a = arg(1);
		snprintf(reinterpret_cast<char*>(mem + a + 8), 32, "%s", t->name.c_str());
		at<u32>(a + 0x30) = t->entry, at<u32>(a + 0x34) = t->stack, at<u32>(a + 0x38) = t->stackSize;
		at<u32>(a + 0x3C) = at<u32>(a + 0x40) = t->priority;
		at<u32>(a + 0x44) = at<u32>(a + 0x48) = t->affinity;
		R(0);
	};
	F["sceKernelChangeThreadPriority"] = [] {
		auto t = g_threads.at(arg(0));
		u32 p = arg(1);
		if(p < 64 || p > 191) return fprintf(stderr, "[SIM] priority %u refused\n", p), R(0x80028106);
		t->priority = p, R(0);
	};
	F["sceKernelChangeThreadCpuAffinityMask"] = [] {
		// SIM_CORES=3: the system keeps the fourth core for itself
		static bool three = getenv("SIM_CORES") && atoi(getenv("SIM_CORES")) == 3;
		if(three && (arg(1) & 0x80000)) return R(0x80028024);
		auto t = g_threads.at(arg(0)); u32 old = t->affinity; t->affinity = arg(1); R(old);
	};
	F["sceKernelGetCpuId"] = [] { u32 a = g_cur->affinity; R(a & 0x80000 && !(a & 0x70000) ? 3 : a & 0x20000 && !(a & 0x10000) ? 1 : a & 0x40000 && !(a & 0x30000) ? 2 : 0); };
	F["sceKernelGetThreadCpuAffinityMask"] = [] { R(g_threads.at(arg(0))->affinity); };
	F["sceKernelGetTLSAddr"] = [] { R(g_cur->tls + arg(0) * 4); };
	F["sceKernelGetThreadTLSAddr"] = [] { R(g_threads.at(arg(0))->tls + arg(1) * 4); };
	F["sceKernelWaitThreadEndCB"] = F["sceKernelWaitThreadEnd"] = [] {
		auto t = g_threads.at(arg(0));
		u32 out = arg(1);
		Block([t, out](u32& r) { if(!t->dead) return false; if(out) at<u32>(out) = t->exitCode; r = 0; return true; }, arg(2));
	};
	F["sceKernelDelayThread"] = [] { Sleep(arg(0)); };
	F["sceKernelExitProcess"] = [] { fprintf(stderr, "[SIM] sceKernelExitProcess(%d) from %s\n", arg(0), caller().c_str()); Backtrace(g_cur); _Exit(3); };
	F["sceKernelGetSystemTimeWide"] = [] { Ret64(now()); };
	F["sceRtcGetCurrentTick"] = [] { at<u64>(arg(0)) = now(); R(0); };
	F["sceKernelGetProcessTimeWide"] = [] { Ret64(now()); };
	F["sceKernelGetProcessTimeLow"] = [] { R(now()); };
	F["sceKernelLibcGettimeofday"] = [] {
		auto t = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
		if(arg(0)) at<u32>(arg(0)) = t / 1000000, at<u32>(arg(0) + 4) = t % 1000000;
		R(0);
	};
	F["sceKernelGetRandomNumber"] = [] { RandomBytes(mem + arg(0), arg(1)); R(0); };
	// synchronisation
	F["sceKernelCreateSema"] = [] { u32 id = newId(); g_semas[id] = {static_cast<int>(arg(2)), static_cast<int>(arg(3))}; R(id); };
	F["sceKernelDeleteSema"] = [] { g_semas.erase(arg(0)); R(0); };
	F["sceKernelWaitSema"] = [] {
		u32 id = arg(0);
		int n = arg(1);
		if(!g_semas.count(id)) return R(0x80028001);
		Block([id, n](u32& r) {
			auto it = g_semas.find(id);
			if(it == g_semas.end()) return r = 0x80028003, true;
			if(it->second.count < n) return false;
			it->second.count -= n, r = 0;
			return true;
		}, arg(2));
	};
	F["sceKernelSignalSema"] = [] {
		auto it = g_semas.find(arg(0));
		if(it == g_semas.end()) return R(0x80028001);
		if(it->second.count + static_cast<int>(arg(1)) > it->second.max) return R(0x80028102);
		it->second.count += arg(1), R(0);
	};
	F["sceKernelCreateMutex"] = [] { u32 id = newId(); g_mutexes[id] = {g_cur->id, static_cast<int>(arg(2)), arg(1)}; R(id); };
	F["sceKernelDeleteMutex"] = [] { g_mutexes.erase(arg(0)); R(0); };
	F["sceKernelLockMutex"] = [] { Lock(g_mutexes, arg(0), arg(1), arg(2)); };
	F["sceKernelUnlockMutex"] = [] { R(Unlock(g_mutexes, arg(0), arg(1))); };
	F["sceKernelCreateLwMutex"] = [] { g_lw[arg(0)] = {g_cur->id, static_cast<int>(arg(3)), arg(2)}; R(0); };
	F["sceKernelDeleteLwMutex"] = [] { g_lw.erase(arg(0)); R(0); };
	F["sceKernelLockLwMutex"] = [] { Lock(g_lw, arg(0), arg(1), arg(2)); };
	F["sceKernelUnlockLwMutex"] = [] { R(Unlock(g_lw, arg(0), arg(1))); };
	F["sceKernelCreateEventFlag"] = [] { u32 id = newId(); g_flags[id] = arg(2); R(id); };
	F["sceKernelDeleteEventFlag"] = [] { g_flags.erase(arg(0)); R(0); };
	F["sceKernelSetEventFlag"] = [] { g_flags[arg(0)] |= arg(1); R(0); };
	F["sceKernelPollEventFlag"] = [] {
		u32 b = g_flags[arg(0)], w = arg(1);
		bool ok = arg(2) & 1 ? (b & w) != 0 : (b & w) == w;
		if(arg(3)) at<u32>(arg(3)) = b;
		R(ok ? 0 : 0x80028103);
	};
	// memory
	F["sceKernelAllocMemBlock"] = [] { R(AllocBlock(str(arg(0)), arg(1), arg(2))); };
	F["sceKernelAllocMemBlockForVM"] = [] { R(arg(1) & 0xFFFFF ? 0x80024B05 : AllocBlock(str(arg(0)), VM, arg(1))); };
	F["sceKernelGetMemBlockBase"] = [] { auto it = g_blocks.find(arg(0)); if(it == g_blocks.end()) return R(0x80024B01); at<u32>(arg(1)) = it->second.base; R(0); };
	F["sceKernelGetFreeMemorySize"] = [] { u32 a = arg(0); at<u32>(a + 4) = RAM_BUDGET - g_ramUsed, at<u32>(a + 8) = CDRAM_BUDGET - g_cdramUsed, at<u32>(a + 12) = 26 << 20; R(0); };
	F["sceKernelFreeMemBlock"] = [] {
		auto it = g_blocks.find(arg(0));
		if(it == g_blocks.end()) return R(0x80024B01);
		uc_mem_unmap(uc, it->second.base, it->second.size);
		(it->second.type == CDRAM ? g_cdramUsed : g_ramUsed) -= it->second.size;
		g_blocks.erase(it), R(0);
	};
	// Writing code: the right belongs to the first thread that asks, until it gives it back; the
	// console says nothing to the others (seen in a crash dump of version 0.16)
	F["sceKernelOpenVMDomain"] = [] { if(!g_vmWriter) g_vmWriter = g_cur->id, fprintf(stderr, "[SIM] code memory: written by %s\n", g_cur->name.c_str()); R(0); };
	F["sceKernelCloseVMDomain"] = [] { if(g_vmWriter == g_cur->id) g_vmWriter = 0; R(0); };
	F["sceKernelSyncVMDomain"] = [] {
		if(!g_vmLocked) uc_mem_protect(uc, g_vmBase, g_vmSize, UC_PROT_READ | UC_PROT_EXEC), g_vmLocked = true;
		u32 a = arg(1), n = arg(2);
		if(a < g_vmBase || a + n > g_vmBase + g_vmSize || (a & 31) || (n & 31)) return fprintf(stderr, "[SIM] bad sync %08X+%X\n", a, n), R(0x80024B05);
		memcpy(g_vmSynced.data() + (a - g_vmBase), mem + a, n);
		uc_ctl_remove_cache(uc, static_cast<u64>(a), static_cast<u64>(a) + n); // as the console: old code may live on until now
		R(0);
	};
	F["sceKernelLoadStartModule"] = [] { fprintf(stderr, "[SIM] load module %s\n", str(arg(0))); R(0x4001F001); };
	// files
	F["sceIoOpen"] = [] {
		TraceFile("open");
		std::string p = HostPath(str(arg(0)));
		u32 f = arg(1);
		int h = (f & 3) == 3 ? O_RDWR : (f & 3) == 2 ? O_WRONLY : O_RDONLY;
		if(f & 0x100) h |= O_APPEND;
		if(f & 0x200) h |= O_CREAT;
		if(f & 0x400) h |= O_TRUNC;
		if(f & 0x800) h |= O_EXCL;
		// shaders: a stand-in the software GXM understands, as if in the cache
		const auto standIn = [](const std::string& n, u32 (&v)[4]) {
			v[0] = SHADER_MAGIC, v[1] = v[2] = v[3] = 0;
			if(!n.compare(0, 6, "gs_fs_")) v[1] = 1, v[2] = strtoul(n.c_str() + 6, nullptr, 16);
			else if(!n.compare(0, 11, "gs_smoke_fs")) v[1] = 16, v[2] = 0x10c09;
			else if(!n.compare(0, 16, "gs_smoke_test_fs")) v[1] = 16, v[2] = 0x13409;
			else if(!n.compare(0, 10, "present_vs")) v[1] = 2;
			else if(!n.compare(0, 10, "present_fs")) v[1] = 3;
			else if(!n.compare(0, 7, "menu_fs")) v[1] = 3, v[2] = 1;
			else if(!n.compare(0, 10, "gs_mesh_vs")) v[1] = 4;
			else if(!n.compare(0, 11, "gs_scene_vs")) v[1] = 5;
			else if(!n.compare(0, 9, "gs_box_vs")) v[1] = 6;
			else if(!n.compare(0, 12, "gs_people_vs")) v[1] = 7;
			else if(!n.compare(0, 14, "gs_building_vs")) v[1] = 8;
			else if(!n.compare(0, 12, "gs_mirror_vs")) v[1] = 9;
			else if(!n.compare(0, 15, "shadow_depth_fs")) v[1] = 10;
			else if(!n.compare(0, 14, "shadow_mask_fs")) v[1] = 11;
			else if(!n.compare(0, 14, "shadow_soft_fs")) v[1] = 12;
			else if(!n.compare(0, 14, "shadow_more_vs")) v[1] = 13;
			else if(!n.compare(0, 14, "shadow_less_vs")) v[1] = 14;
			else if(!n.compare(0, 16, "shadow_volume_vs")) v[1] = 15;
		};
		if(!strcmp(str(arg(0)), "app0:shaders.bin"))
		{
			std::ifstream real(p, std::ios::binary);
			std::vector<char> pack((std::istreambuf_iterator<char>(real)), {});
			for(u32 i = 0, n = pack.size() > 8 ? *reinterpret_cast<u32*>(&pack[4]) : 0; i < n; i++)
			{
				const char* entry = &pack[8 + i * 56];
				u32 v[4];
				standIn(entry, v);
				const u32 place = *reinterpret_cast<const u32*>(entry + 48);
				if(place & 15 || memcmp(&pack[place], "GXP", 4)) fprintf(stderr, "[SIM] program %s of the package is wrong\n", entry);
				memcpy(&pack[place], v, 16);
			}
			p = HostPath("ux0:data/sm2vita/standin.bin");
			std::ofstream(p, std::ios::binary).write(pack.data(), pack.size());
		}
		auto g = p.rfind("/shaders/");
		if(g != std::string::npos && !(f & 0x200))
		{
			std::string n = p.substr(g + 9);
			// the package's own are real programs: only checked, never written to
			if(!strncmp(str(arg(0)), "app0:", 5))
			{
				char magic[4] = {};
				std::ifstream(p, std::ios::binary).read(magic, 4);
				if(memcmp(magic, "GXP", 4)) return R(0x80010002);
				p = HostPath("ux0:data/sm2vita/standin.gxp");
			}
			else fprintf(stderr, "[SIM] NOT IN THE PACKAGE: ");
			u32 v[4];
			standIn(n, v);
			std::ofstream(p, std::ios::binary).write(reinterpret_cast<char*>(v), 16);
			fprintf(stderr, "[SIM] shader %s\n", n.c_str());
		}
		int fd = open(p.c_str(), h, 0644);
		if(fd < 0) return R(Err());
		u32 id = newId();
		g_files[id] = {fd, nullptr, p};
		R(id);
	};
	F["sceIoClose"] = [] { if(auto f = GetFile()) close(f->fd), g_files.erase(arg(0)), R(0); };
	F["sceIoRead"] = [] { if(auto f = GetFile()) { int n = read(f->fd, mem + arg(1), arg(2)); R(n < 0 ? Err() : n); } };
	F["sceIoPread"] = [] { if(auto f = GetFile()) { int n = pread(f->fd, mem + arg(1), arg(2), arg(4) | static_cast<u64>(arg(5)) << 32); R(n < 0 ? Err() : n); } };
	F["sceIoWrite"] = [] {
		auto f = GetFile();
		if(!f) return;
		if(f->path.find("/log.txt") != std::string::npos || f->path.find("/stderr.txt") != std::string::npos) fwrite(mem + arg(1), 1, arg(2), stderr);
		int n = write(f->fd, mem + arg(1), arg(2));
		R(n < 0 ? Err() : n);
		static const int slow = getenv("SM2_SLOWCARD") ? atoi(getenv("SM2_SLOWCARD")) : 0; // us for a write, as the memory card
		if(slow) fprintf(stderr, "[SIM] card: thread %s, %u bytes to %s\n", g_cur->name.c_str(), arg(2), f->path.substr(f->path.rfind('/') + 1).c_str());
		if(slow) Sleep(slow);
	};
	F["sceIoLseek"] = [] { if(auto f = GetFile()) Ret64(lseek(f->fd, arg(2) | static_cast<u64>(arg(3)) << 32, arg(4))); else Ret64(-1); };
	F["sceIoLseek32"] = [] { if(auto f = GetFile()) R(lseek(f->fd, static_cast<int>(arg(1)), arg(2))); };
	F["sceIoGetstat"] = [] { TraceFile("stat"); struct stat s; if(stat(HostPath(str(arg(0))).c_str(), &s)) return R(Err()); PutStat(arg(1), s); R(0); };
	F["sceIoGetstatByFd"] = [] { struct stat s; if(auto f = GetFile()) { if(fstat(f->fd, &s)) return R(Err()); PutStat(arg(1), s); R(0); } };
	F["sceIoMkdir"] = [] { TraceFile("mkdir"); R(mkdir(HostPath(str(arg(0))).c_str(), 0755) ? Err() : 0); };
	F["sceIoRename"] = [] { TraceFile("rename"); R(rename(HostPath(str(arg(0))).c_str(), HostPath(str(arg(1))).c_str()) ? Err() : 0); };
	F["sceIoRemove"] = F["sceIoRmdir"] = [] {
		TraceFile("remove");
		if(strstr(str(arg(0)), "/vfs/mc")) return R(remove(HostPath(str(arg(0))).c_str()) ? Err() : 0); // the simulated memory cards only
		fprintf(stderr, "[SIM] removal of %s: not done\n", str(arg(0))); R(0); };
	F["sceIoDopen"] = [] { TraceFile("opendir"); auto p = HostPath(str(arg(0))); DIR* d = opendir(p.c_str()); if(!d) return R(Err()); u32 id = newId(); g_files[id] = {-1, d, p}; R(id); };
	F["sceIoDread"] = [] {
		auto f = GetFile();
		if(!f) return;
		dirent* e;
		while((e = readdir(f->dir)) && e->d_name[0] == '.') {}
		if(!e) return R(0);
		struct stat s = {};
		stat((f->path + "/" + e->d_name).c_str(), &s);
		PutStat(arg(1), s);
		snprintf(reinterpret_cast<char*>(mem + arg(1) + 88), 256, "%s", e->d_name);
		R(1);
	};
	F["sceIoDclose"] = [] { if(auto f = GetFile()) closedir(f->dir), g_files.erase(arg(0)), R(0); };
	// clock
	F["sceRtcGetCurrentClock"] = [] { PutTime(arg(0), time(nullptr) + static_cast<int>(arg(1)) * 60); R(0); };
	F["sceRtcGetTick"] = [] { at<u64>(arg(1)) = (static_cast<u64>(GetTime(arg(0))) + 62135596800ull) * 1000000; R(0); };
	F["sceRtcSetTick"] = [] { PutTime(arg(0), at<u64>(arg(1)) / 1000000 - 62135596800ull); R(0); };
	F["sceRtcConvertUtcToLocalTime"] = [] { at<u64>(arg(1)) = at<u64>(arg(0)); R(0); };
	F["sceRtcGetTime_t"] = [] { at<u32>(arg(1)) = GetTime(arg(0)); R(0); };
	F["sceRtcSetTime_t"] = [] { PutTime(arg(0), arg(1)); R(0); };
	// screen, pad, sound
	F["sceDisplaySetFrameBuf"] = [] {
		u32 a = arg(0);
		if(!a) return R(0);
		std::lock_guard<std::mutex> lock(g_screenMutex);
		if(at<u32>(a) != 24 || at<u32>(a + 8) != 960) fprintf(stderr, "[SIM] odd frame buffer\n");
		auto p = &at<u32>(at<u32>(a + 4));
		g_screenAt = p;
		g_screen.assign(p, p + 960 * 544);
		MarkPicture(p);
		R(0);
	};
	F["sceDisplayGetVcount"] = [] { R(u32(now() / 16667)); };
	F["sceDisplayWaitVblankStart"] = [] { Sleep(16667 - now() % 16667); };
	F["sceTouchPeek"] = [] { memset(mem + arg(1), 0, 16); R(1); };
	F["sceAudioOutOpenPort"] = [] { fprintf(stderr, "[SIM] sound port type %d, %d samples, %d Hz\n", arg(0), arg(1), arg(2)); R(1); };
	F["sceAudioOutOutput"] = [] { Sleep(1024 * 1000000ull / 44100); };
	// GXM
	F["sceGxmInitialize"] = [] { g_cdramUsed += 16 << 20; /* the console had not 104 MB left (2026-12-23) */ g_dqMax = at<u32>(arg(0) + 4), g_dqCallback = at<u32>(arg(0) + 8); R(0); };
	F["sceGxmMapMemory"] = [] { g_gpuMapped[arg(0)] = arg(1); R(0); };
	F["sceGxmMapFragmentUsseMemory"] = F["sceGxmMapVertexUsseMemory"] = [] { at<u32>(arg(2)) = 0; R(0); };
	F["sceGxmCreateContext"] = [] { at<u32>(arg(1)) = GX + GX_CTX; R(0); };
	F["sceGxmShaderPatcherCreate"] = [] { at<u32>(arg(1)) = GX + GX_PATCH; R(0); };
	F["sceGxmShaderPatcherRegisterProgram"] = [] { at<u32>(arg(2)) = arg(1); R(0); };
	F["sceGxmProgramCheck"] = [] { R(at<u32>(arg(0)) == SHADER_MAGIC ? 0 : 0x805B0000); };
	F["sceGxmProgramGetDefaultUniformBufferSize"] = [] { R(64); };
	F["sceGxmProgramFindParameterByName"] = [] { auto p = sceGxmProgramFindParameterByName(Program(arg(0)), str(arg(1))); R(p ? GX + GX_PARAMS + p->slot * 16 : 0); };
	F["sceGxmProgramParameterGetResourceIndex"] = [] { R((arg(0) - GX) / 16); };
	F["sceGxmGetNotificationRegion"] = [] { R(GX + GX_NOTIF); };
	F["sceGxmNotificationWait"] = [] { SceGxmNotification n; sceGxmNotificationWait(Notif(arg(0), n)); R(0); };
	F["sceGxmFinish"] = [] { sceGxmFinish(nullptr); };
	F["sceGxmSyncObjectCreate"] = [] { static u32 n = GX + GX_SYNC; at<u32>(arg(0)) = n += 16; R(0); };
	F["sceGxmCreateRenderTarget"] = [] {
		SceGxmRenderTargetParams q = {};
		q.width = at<uint16_t>(arg(0) + 4), q.height = at<uint16_t>(arg(0) + 6), q.scenesPerFrame = at<uint16_t>(arg(0) + 8);
		if(q.scenesPerFrame > 8 || !q.scenesPerFrame || !q.width) return fprintf(stderr, "[SIM] render target refused\n"), R(0x805B0004);
		SceGxmRenderTarget* rt;
		sceGxmCreateRenderTarget(&q, &rt);
		g_rts.push_back(rt);
		at<u32>(arg(1)) = g_rts.size();
		R(0);
	};
	F["sceGxmColorSurfaceInit"] = [] {
		u32 a = arg(0), w = arg(5), h = arg(6), stride = arg(7), data = arg(8);
		if((data & 3) || (stride & 1) || !w || w > 4096) return R(0x805B0004);
		NeedGpu(data, "colour surface"), NeedGpu(data + stride * h * 4 - 4, "colour surface end");
		at<u32>(a) = w, at<u32>(a + 4) = h, at<u32>(a + 8) = stride, at<u32>(a + 12) = data;
		R(0);
	};
	F["sceGxmDepthStencilSurfaceInit"] = [] {
		u32 a = arg(0), stride = arg(3), data = arg(4), stencil = arg(1) == REAL_SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8 ? arg(5) : 0;
		if((stride & 31) || (data & 15) || (stencil & 15) || (arg(1) == REAL_SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8) != !!stencil) return fprintf(stderr, "[SIM] depth surface refused\n"), R(0x805B0004);
		NeedGpu(data, "depth surface");
		if(stencil) NeedGpu(stencil, "stencil surface");
		at<u32>(a) = stride, at<u32>(a + 4) = data, at<u32>(a + 8) = stencil;
		R(0);
	};
	F["sceGxmDepthStencilSurfaceInitDisabled"] = [] { at<u32>(arg(0)) = at<u32>(arg(0) + 4) = at<u32>(arg(0) + 8) = 0; R(0); };
	F["sceGxmBeginScene"] = [] {
		u32 cs = arg(6), ds = arg(7);
		SceGxmColorSurface c = {at<u32>(cs), at<u32>(cs + 4), at<u32>(cs + 8), &at<u32>(at<u32>(cs + 12))};
		SceGxmDepthStencilSurface d = {at<u32>(ds), at<u32>(ds + 4) ? &at<float>(at<u32>(ds + 4)) : nullptr, at<u32>(ds + 8) ? mem + at<u32>(ds + 8) : nullptr};
		R(sceGxmBeginScene(nullptr, 0, g_rts.at(arg(2) - 1), nullptr, nullptr, nullptr, &c, &d));
	};
	F["sceGxmEndScene"] = [] { SceGxmNotification v, f; R(sceGxmEndScene(nullptr, Notif(arg(1), v), Notif(arg(2), f))); };
	F["sceGxmSetDefaultRegionClipAndViewport"] = [] { sceGxmSetDefaultRegionClipAndViewport(nullptr, arg(1), arg(2)); };
	F["sceGxmSetRegionClip"] = [] { sceGxmSetRegionClip(nullptr, 0, arg(2), arg(3), arg(4), arg(5)); };
	F["sceGxmSetViewport"] = [] { sceGxmSetViewport(nullptr, farg(1), farg(2), farg(3), farg(4), farg(5), farg(6)); };
	// the import itself takes its floats in s0-s5; sceGxmSetViewport is the SDK's wrapper around it
	F["__vita_softfp_target_sceGxmSetViewport"] = [] {
		float f[6];
		for(int i = 0; i < 6; i++) uc_reg_read(uc, UC_ARM_REG_S0 + i, &f[i]);
		sceGxmSetViewport(nullptr, f[0], f[1], f[2], f[3], f[4], f[5]);
	};
	F["sceGxmSetFrontDepthFunc"] = [] {
		u32 v = arg(1);
		sceGxmSetFrontDepthFunc(nullptr, v == REAL_SCE_GXM_DEPTH_FUNC_NEVER ? SCE_GXM_DEPTH_FUNC_NEVER : v == REAL_SCE_GXM_DEPTH_FUNC_GREATER ? SCE_GXM_DEPTH_FUNC_GREATER : v == REAL_SCE_GXM_DEPTH_FUNC_GREATER_EQUAL ? SCE_GXM_DEPTH_FUNC_GREATER_EQUAL : SCE_GXM_DEPTH_FUNC_ALWAYS);
	};
	F["sceGxmSetFrontFragmentProgramEnable"] = [] { sceGxmSetFrontFragmentProgramEnable(nullptr, arg(1) != 0x00200000u); };
	F["sceGxmSetFrontDepthWriteEnable"] = [] { sceGxmSetFrontDepthWriteEnable(nullptr, arg(1) == REAL_SCE_GXM_DEPTH_WRITE_ENABLED); };
	F["sceGxmSetFrontStencilRef"] = [] { sceGxmSetFrontStencilRef(nullptr, arg(1)); };
	F["sceGxmSetFrontStencilFunc"] = [] {
		auto op = [](u32 v) {
			if(v != REAL_SCE_GXM_STENCIL_OP_KEEP && v != REAL_SCE_GXM_STENCIL_OP_ZERO && v != REAL_SCE_GXM_STENCIL_OP_INCR_WRAP && v != REAL_SCE_GXM_STENCIL_OP_DECR_WRAP) fprintf(stderr, "[SIM] stencil operation %08X\n", v);
			return v == REAL_SCE_GXM_STENCIL_OP_ZERO ? SCE_GXM_STENCIL_OP_ZERO : v == REAL_SCE_GXM_STENCIL_OP_INCR_WRAP ? SCE_GXM_STENCIL_OP_INCR_WRAP : v == REAL_SCE_GXM_STENCIL_OP_DECR_WRAP ? SCE_GXM_STENCIL_OP_DECR_WRAP : SCE_GXM_STENCIL_OP_KEEP;
		};
		if(arg(1) != REAL_SCE_GXM_STENCIL_FUNC_ALWAYS && arg(1) != REAL_SCE_GXM_STENCIL_FUNC_NOT_EQUAL) fprintf(stderr, "[SIM] stencil test %08X\n", arg(1));
		sceGxmSetFrontStencilFunc(nullptr, arg(1) == REAL_SCE_GXM_STENCIL_FUNC_NOT_EQUAL ? SCE_GXM_STENCIL_FUNC_NOT_EQUAL : SCE_GXM_STENCIL_FUNC_ALWAYS, op(arg(2)), op(arg(3)), op(arg(4)), arg(5), arg(6));
	};
	F["sceGxmSetBackStencilFunc"] = [] {
		auto op = [](u32 v) {
			if(v != REAL_SCE_GXM_STENCIL_OP_KEEP && v != REAL_SCE_GXM_STENCIL_OP_ZERO && v != REAL_SCE_GXM_STENCIL_OP_INCR_WRAP && v != REAL_SCE_GXM_STENCIL_OP_DECR_WRAP) fprintf(stderr, "[SIM] stencil operation %08X\n", v);
			return v == REAL_SCE_GXM_STENCIL_OP_ZERO ? SCE_GXM_STENCIL_OP_ZERO : v == REAL_SCE_GXM_STENCIL_OP_INCR_WRAP ? SCE_GXM_STENCIL_OP_INCR_WRAP : v == REAL_SCE_GXM_STENCIL_OP_DECR_WRAP ? SCE_GXM_STENCIL_OP_DECR_WRAP : SCE_GXM_STENCIL_OP_KEEP;
		};
		if(arg(1) != REAL_SCE_GXM_STENCIL_FUNC_ALWAYS && arg(1) != REAL_SCE_GXM_STENCIL_FUNC_NOT_EQUAL) fprintf(stderr, "[SIM] stencil test %08X\n", arg(1));
		sceGxmSetBackStencilFunc(nullptr, arg(1) == REAL_SCE_GXM_STENCIL_FUNC_NOT_EQUAL ? SCE_GXM_STENCIL_FUNC_NOT_EQUAL : SCE_GXM_STENCIL_FUNC_ALWAYS, op(arg(2)), op(arg(3)), op(arg(4)), arg(5), arg(6));
	};
	F["sceGxmSetTwoSidedEnable"] = [] { sceGxmSetTwoSidedEnable(nullptr, arg(1) == REAL_SCE_GXM_TWO_SIDED_ENABLED ? SCE_GXM_TWO_SIDED_ENABLED : SCE_GXM_TWO_SIDED_DISABLED); };
	F["sceGxmSetBackDepthFunc"] = [] {
		u32 v = arg(1);
		sceGxmSetBackDepthFunc(nullptr, v == REAL_SCE_GXM_DEPTH_FUNC_NEVER ? SCE_GXM_DEPTH_FUNC_NEVER : v == REAL_SCE_GXM_DEPTH_FUNC_GREATER ? SCE_GXM_DEPTH_FUNC_GREATER : v == REAL_SCE_GXM_DEPTH_FUNC_GREATER_EQUAL ? SCE_GXM_DEPTH_FUNC_GREATER_EQUAL : SCE_GXM_DEPTH_FUNC_ALWAYS);
	};
	F["sceGxmSetBackFragmentProgramEnable"] = [] { sceGxmSetBackFragmentProgramEnable(nullptr, arg(1) != 0x00200000u); };
	F["sceGxmSetBackDepthWriteEnable"] = [] { sceGxmSetBackDepthWriteEnable(nullptr, arg(1) == REAL_SCE_GXM_DEPTH_WRITE_ENABLED); };
	F["sceGxmSetVertexProgram"] = [] { sceGxmSetVertexProgram(nullptr, g_vps.at(arg(1) - 1)); };
	F["sceGxmSetFragmentProgram"] = [] { sceGxmSetFragmentProgram(nullptr, g_fps.at(arg(1) - 1)); };
	F["sceGxmShaderPatcherCreateVertexProgram"] = [] {
		SceGxmVertexProgram* p;
		static const struct { u32 offset, format, count; } wants[7][16] = {{{0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 3}, {12, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4}, {16, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 3}, {28, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4}, {}, {}, {8, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 1}},
			{{16, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U16, 3}, {12, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4}, {0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 3}, {28, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4}, {}, {}, {24, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U16, 2}},
			{{0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_S16, 3}, {12, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8, 4}, {}, {}, {}, {}, {}, {6, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8, 2}, {8, REAL_SCE_GXM_ATTRIBUTE_FORMAT_S16, 2}},
			{{0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U16, 3}, {12, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8, 4}, {}, {}, {}, {}, {}, {6, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8, 2}, {8, REAL_SCE_GXM_ATTRIBUTE_FORMAT_S16, 2}},
			{{0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_S16, 3}, {12, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8, 4}, {}, {}, {}, {}, {}, {6, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8, 2}, {8, REAL_SCE_GXM_ATTRIBUTE_FORMAT_S16, 2}},
			{{}, {}, {}, {}, {}, {}, {}, {8, REAL_SCE_GXM_ATTRIBUTE_FORMAT_S8, 4}, {}, {}, {0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 2}, {8, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U16, 4}, {16, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8, 4}, {0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_S8, 4}, {4, REAL_SCE_GXM_ATTRIBUTE_FORMAT_S8, 4}, {0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_S8, 4}},
			{{0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 3}, {20, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8, 4}, {}, {}, {}, {}, {}, {}, {12, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 2}}}; // by slot of g_names, from aPos on
		const bool strips = mem[arg(2) + 4] == REAL_SCE_GXM_ATTRIBUTE_FORMAT_U16;
		const bool boxes = Program(arg(1))->kind == 6;
		if(arg(5) != (boxes ? 3 : 1) || at<uint16_t>(arg(4) + 2) != REAL_SCE_GXM_INDEX_SOURCE_INDEX_16BIT || (boxes && (at<uint16_t>(arg(4)) != 12 || at<uint16_t>(arg(4) + 4) != 20 || at<uint16_t>(arg(4) + 6) != REAL_SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT || at<uint16_t>(arg(4) + 8) != 4 || at<uint16_t>(arg(4) + 10) != REAL_SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT))) fprintf(stderr, "[SIM] vertex streams are wrong\n");
		if(Program(arg(1))->kind >= 13) // the volumes of the shadows: aPos, aDepth, aCol
		{
			const bool small = Program(arg(1))->kind == 15; // VOLUME_VERTEX: aPos, aDepth
			static const u32 wants[2][3][3] = {{{0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 3}, {8, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 1}, {12, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4}}, {{0, REAL_SCE_GXM_ATTRIBUTE_FORMAT_U16, 2}, {4, REAL_SCE_GXM_ATTRIBUTE_FORMAT_F32, 1}}};
			const auto& want = wants[small];
			const u32 count = small ? 2 : 3;
			if(at<uint16_t>(arg(4)) != (small ? 8 : 32)) fprintf(stderr, "[SIM] vertex streams are wrong\n");
			for(u32 i = 0; i < count; i++)
				if(u32 a = arg(2) + i * 8; arg(3) != count || at<uint16_t>(a) || at<uint16_t>(a + 2) != want[i][0] || mem[a + 4] != want[i][1] || mem[a + 5] != want[i][2]) fprintf(stderr, "[SIM] vertex attribute %u of the volumes is wrong\n", i);
			SceGxmVertexAttribute first = {};
			first.format = SCE_GXM_ATTRIBUTE_FORMAT_F32;
			sceGxmShaderPatcherCreateVertexProgram(nullptr, Program(arg(1)), &first, 1, nullptr, 0, &p);
			g_vps.push_back(p);
			at<u32>(arg(6)) = g_vps.size();
			return R(0);
		}
		auto& want = wants[boxes ? 5 : Program(arg(1))->kind >= 8 ? 6 : Program(arg(1))->kind == 5 || Program(arg(1))->kind == 7 ? 4 : strips + (Program(arg(1))->kind == 4 ? 2 : 0)];
		for(u32 i = 0; i < arg(3); i++)
		{
			u32 a = arg(2) + i * 8, slot = at<uint16_t>(a + 6) - 10;
			if(slot > 15 || at<uint16_t>(a) != (slot == 15 ? 2 : slot >= 10 && slot < 13) || !want[slot].count || at<uint16_t>(a + 2) != want[slot].offset || mem[a + 4] != want[slot].format || mem[a + 5] != want[slot].count) fprintf(stderr, "[SIM] vertex attribute %u is wrong\n", i);
		}
		SceGxmVertexAttribute first = {};
		first.format = strips ? SCE_GXM_ATTRIBUTE_FORMAT_U16 : SCE_GXM_ATTRIBUTE_FORMAT_F32;
		sceGxmShaderPatcherCreateVertexProgram(nullptr, Program(arg(1)), &first, 1, nullptr, 0, &p);
		g_vps.push_back(p);
		at<u32>(arg(6)) = g_vps.size();
		R(0);
	};
	F["sceGxmShaderPatcherCreateFragmentProgram"] = [] {
		SceGxmFragmentProgram* p;
		SceGxmBlendInfo b = {};
		if(arg(4)) memcpy(&b, mem + arg(4), sizeof(b));
		sceGxmShaderPatcherCreateFragmentProgram(nullptr, Program(arg(1)), 0, 0, arg(4) ? &b : nullptr, nullptr, &p);
		g_fps.push_back(p);
		at<u32>(arg(6)) = g_fps.size();
		R(0);
	};
	F["sceGxmReserveVertexDefaultUniformBuffer"] = [] { void* b; at<u32>(arg(1)) = GX + GX_VU; R(sceGxmReserveVertexDefaultUniformBuffer(nullptr, &b)); };
	F["sceGxmReserveFragmentDefaultUniformBuffer"] = [] { void* b; at<u32>(arg(1)) = GX + GX_FU; R(sceGxmReserveFragmentDefaultUniformBuffer(nullptr, &b)); };
	F["sceGxmSetUniformDataF"] = [] {
		SceGxmProgramParameter p = {static_cast<int>((arg(1) - GX) / 16)};
		void* FakeUniforms(bool);
		void* b = FakeUniforms(arg(0) != GX + GX_VU);
		sceGxmSetUniformDataF(b, &p, arg(2), arg(3), &at<float>(arg(4)));
		R(0);
	};
	F["sceGxmTextureInitLinear"] = [] {
		u32 a = arg(0), data = arg(1), f = arg(2), w = arg(3), h = arg(4);
		if((data & 15) || !w || !h || w > 4095 || h > 4095) return R(0x805B0004);
		NeedGpu(data, "texture");
		if(f != REAL_SCE_GXM_TEXTURE_FORMAT_P8_ABGR && f != REAL_SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR) fprintf(stderr, "[SIM] texture format %08X\n", f);
		at<u32>(a) = data, at<u32>(a + 4) = 0;
		at<u32>(a + 8) = w | h << 12 | (f == REAL_SCE_GXM_TEXTURE_FORMAT_P8_ABGR) << 24, at<u32>(a + 12) = 0;
		R(0);
	};
	F["sceGxmTextureInitTiled"] = [] {
		u32 a = arg(0), data = arg(1), f = arg(2), w = arg(3), h = arg(4);
		if((data & 15) || !w || !h || w > 4095 || h > 4095) return R(0x805B0004);
		NeedGpu(data, "tiled texture"), NeedGpu(data + w * h * 4 - 4, "tiled texture end");
		if(f != REAL_SCE_GXM_TEXTURE_FORMAT_F32_R) fprintf(stderr, "[SIM] tiled texture format %08X\n", f);
		at<u32>(a) = data, at<u32>(a + 4) = 0, at<u32>(a + 8) = w | h << 12 | 1 << 25, at<u32>(a + 12) = 0;
		R(0);
	};
	auto bit = [](int b, u32 one) { return [b, one] { auto& w = at<u32>(arg(0) + 12); w = (w & ~(1u << b)) | (arg(1) == one ? 1u << b : 0); R(0); }; };
	F["sceGxmTextureSetHeight"] = [] { u32 h = arg(1); if(!h || h > 4095) return R(0x805B0004); auto& w = at<u32>(arg(0) + 8); w = (w & ~(4095u << 12)) | h << 12; R(0); };
	F["sceGxmTextureSetUAddrMode"] = bit(0, REAL_SCE_GXM_TEXTURE_ADDR_CLAMP);
	F["sceGxmTextureSetVAddrMode"] = bit(1, REAL_SCE_GXM_TEXTURE_ADDR_CLAMP);
	F["sceGxmTextureSetMagFilter"] = bit(2, REAL_SCE_GXM_TEXTURE_FILTER_LINEAR);
	F["sceGxmTextureSetMinFilter"] = bit(3, REAL_SCE_GXM_TEXTURE_FILTER_LINEAR);
	F["sceGxmTextureSetPalette"] = [] { if(arg(1) & 63) return fprintf(stderr, "[SIM] palette not aligned\n"), R(0x805B0004); NeedGpu(arg(1), "palette"); at<u32>(arg(0) + 4) = arg(1); R(0); };
	F["sceGxmSetFragmentTexture"] = [] { auto t = Tex(arg(2)); sceGxmSetFragmentTexture(nullptr, 0, &t); R(0); };
	F["sceGxmSetVertexUniformBuffer"] = [] { NeedGpu(arg(2), "bones"), NeedGpu(arg(2) + 88 * 16 - 4, "bones end"); if(arg(1)) fprintf(stderr, "[SIM] vertex uniform buffer %u\n", arg(1)); R(sceGxmSetVertexUniformBuffer(nullptr, 0, mem + arg(2))); };
	F["sceGxmSetVertexStream"] = [] { NeedGpu(arg(2), "vertices"); sceGxmSetVertexStream(nullptr, arg(1), mem + arg(2)); R(0); };
	F["sceGxmDrawInstanced"] = [] { NeedGpu(arg(3), "indices"); R(sceGxmDrawInstanced(nullptr, 0, 0, mem + arg(3), arg(4), arg(5))); };
	F["sceGxmDraw"] = [] { NeedGpu(arg(3), "indices"); R(sceGxmDraw(nullptr, 0, 0, mem + arg(3), arg(4))); };
	F["sceGxmDisplayQueueAddEntry"] = [] {
		uint64_t data = at<u32>(arg(2)) | uint64_t(at<u32>(arg(2) + 4)) << 32; // copied: the caller's variable can change
		Block([data](u32& r) {
			if(g_dq.size() >= g_dqMax) return false;
			g_dq.push_back(data), r = 0;
			return true;
		});
	};
}

// GXM's display thread: one callback at a time
static void DisplayQueue()
{
	if(g_dqRunning && !g_dqThread->dead) return;
	if(g_dqRunning) g_dq.pop_front(), g_dqRunning = false;
	if(g_dq.empty()) return;
	if(!g_dqThread) g_dqThread = NewThread("gxm-display", g_dqCallback, 0x4000), g_dqThread->priority = 64;
	at<u32>(GX + GX_CB) = u32(g_dq.front()), at<u32>(GX + GX_CB + 4) = u32(g_dq.front() >> 32);
	StartThread(g_dqThread, GX + GX_CB, 0, false);
	g_dqRunning = true;
}

//------------------------------------------------------------ hooks
bool g_profiling;
static std::map<std::pair<u32, std::string>, u32> g_calls, g_callers;
static void OnInterrupt(uc_engine*, uint32_t no, void*)
{
	u32 pc = reg(UC_ARM_REG_PC);
	if(no != 2)
	{
		fprintf(stderr, "[SIM] EXCEPTION %u (1 undefined instruction, 3/4 abort) opcode %08X\n", no, at<u32>(pc & ~1u));
		Backtrace(g_cur);
		_Exit(2);
	}
	auto& i = g_imports.at(at<u32>(pc - 4) & 0xFFFFFF);
	if(!i.f)
	{
		fprintf(stderr, "[SIM] system call without a stand-in: %s, from %s\n", i.name.c_str(), caller().c_str());
		Backtrace(g_cur);
		_Exit(2);
	}
	extern bool g_profiling;
	if(g_profiling)
	{
		// who asks: the names of the functions whose return addresses are on the stack
		std::string key = i.name + " (" + (i.name == "sceClibMemcpy" ? std::to_string(arg(2)) + " bytes, " : "") + caller() + ")";
		u32 sp = reg(UC_ARM_REG_SP), last = 0;
		int n = 0;
		for(u32 a = sp & ~3u; a < sp + 0x180 && n < 5; a += 4)
		{
			u32 v = at<u32>(a), p = v & ~1u;
			if(!((v & 1) && v > g_textLo + 8 && v < g_textHi && ((at<uint16_t>(p - 4) & 0xF800) == 0xF000 || (at<uint16_t>(p - 2) & 0xFF80) == 0x4780))) continue;
			auto w = where(v);
			w = w.size() > 9 ? w.substr(9, w.rfind('+') - 9) : w;
			key += " < " + w.substr(0, 60), n++;
		}
		g_calls[{g_cur->id, i.name}]++, g_callers[{g_cur->id, key}]++;
	}
	i.f();
}
static bool OnBadMemory(uc_engine*, uc_mem_type type, uint64_t a, int size, int64_t, void*)
{
	if(type == UC_MEM_WRITE_PROT && a >= g_vmBase && a < g_vmBase + g_vmSize)
	{
		if(g_cur->id == g_vmWriter || getenv("SM2_VMFREE")) return g_vmLocked = false, uc_mem_protect(uc, g_vmBase, g_vmSize, UC_PROT_ALL) == UC_ERR_OK; // until its next sync
		fprintf(stderr, "[SIM] %s writes code without the right to\n", g_cur->name.c_str());
	}
	const char* n = type == UC_MEM_READ_UNMAPPED ? "read" : type == UC_MEM_WRITE_UNMAPPED ? "write" : type == UC_MEM_FETCH_UNMAPPED ? "fetch" : "protection";
	fprintf(stderr, "[SIM] CRASH: %s at %08X (%d bytes)\n", n, static_cast<u32>(a), size);
	for(auto& t : g_threads)
		if(a < t.second->stack && a + 0x10000 >= t.second->stack) fprintf(stderr, "  just under the stack of %s: STACK OVERFLOW\n", t.second->name.c_str());
	Backtrace(g_cur);
	// SM2_DUMP=1: the words the registers point to
	for(int i = 0; i < 13 && getenv("SM2_DUMP"); i++)
	{
		u32 p = reg(g_regs[i]) & ~3u;
		if(p < 0x81000000 || p > 0xA8000000 || msync(mem + (p & ~0x3FFFu), 0x4000, MS_ASYNC)) continue;
		fprintf(stderr, "  [r%d]", i);
		for(int k = 0; k < 14; k++) fprintf(stderr, " %08X", at<u32>(p + k * 4));
		fputc('\n', stderr);
	}
	fflush(stderr);
	_Exit(2);
}
// SM2_SOUND=file: a line for each packet of sound the emulator mixed: hash of its samples, hash of the PS2's 32 MB at that moment.
// The same for two versions of the program: the game did the same things, at the same time
static void OnSound(uc_engine*, uint64_t, uint32_t, void*)
{
	static FILE* f = fopen(getenv("SM2_SOUND"), "w");
	const auto hash = [](const void* v, size_t n) { u64 h = 0xCBF29CE484222325; auto p = static_cast<const char*>(v); for(size_t i = 0; i + 8 <= n; i += 8) h = (h ^ *reinterpret_cast<const u64*>(p + i)) * 0x100000001B3, h ^= h >> 32; return h; };
	const u32 ram = at<u32>(g_addr.at("ram"));
	// SM2_SOUND_RAM=n: the whole memory at that packet, in <file>.ram
	static int packet = 0;
	if(const char* n = getenv("SM2_SOUND_RAM")) if(packet++ == atoi(n) && ram) if(FILE* d = fopen((std::string(getenv("SM2_SOUND")) + ".ram").c_str(), "wb")) fwrite(mem + ram, 1, 32 << 20, d), fclose(d);
	fprintf(f, "%016llx %016llx\n", (unsigned long long)hash(mem + arg(1), arg(2) * 2), ram ? (unsigned long long)hash(mem + ram, 32 << 20) : 0ull), fflush(f);
}
static void OnThrow(uc_engine*, uint64_t, uint32_t, void*)
{
	static int said = 0;
	if(said++ >= 6) return;
	fprintf(stderr, "[SIM] C++ exception, type %s\n", str(at<u32>(arg(1) + 4))); // type_info: vtable, name
	Backtrace(g_cur);
}
// Threads change only at the start of a block: with Unicorn's own timer, a strex
// is sometimes done twice, which breaks reference counts (no fault of the guest)
static u64 g_quantumEnd;
// VU1 starts by address and code there: how many, ARM instructions run in the JIT since (IOP and VU0 blocks too)
struct VuStart { u32 starts; u64 jit; };
static std::map<std::pair<u32, u64>, VuStart> g_vuStarts;
static VuStart* g_vuNow;
static void OnVu1(uc_engine*, uint64_t, uint32_t, void*)
{
	u32 a = arg(4) & 0x3FF8, micro = arg(2);
	g_vuNow = &g_vuStarts[{a, at<u64>(micro + a) ^ at<u64>(micro + ((a + 8) & 0x3FFF)) * 31}];
	g_vuNow->starts++;
}
// SM2_PROF=<vblank>,<vblank>,...: how often each block of code ran between two
// of these, written to prof<i>.bin (read by prof.py)
uint8_t g_uncached[1 << 20]; // by page: not cached
struct Ran { u32 count, size; u32 miss[10]; }; // the last two: those of L2_READ that come from the code; TLB, for the code
// SM2_CACHE=1: caches of the Cortex-A9 during the profile, one core per thread (L1 32 KB + 32 KB, 4 ways,
// L2 2 MB shared, 8 ways, lines of 32 bytes; TLB of 128 entries, 2 ways, pages of 4 KB or 1 MB)
enum { M_L1D_READ, M_L1D_WRITE, M_L2_READ, M_L2_WRITE, M_L1I, M_TLB, M_UNC_READ, M_UNC_WRITE };
template <int SETS, int WAYS> struct Cache
{
	u32 tag[SETS][WAYS] = {};
	bool Miss(u32 line)
	{
		auto t = tag[line % SETS];
		u32 v = line + 1;
		for(int i = 0; i < WAYS; i++)
			if(t[i] == v)
			{
				for(; i; i--) t[i] = t[i - 1];
				t[0] = v;
				return false;
			}
		for(int i = WAYS - 1; i; i--) t[i] = t[i - 1];
		t[0] = v;
		return true;
	}
};
struct Core { Cache<256, 4> data, code; Cache<64, 2> tlb; Cache<8192, 8>* own = nullptr; };
static bool g_cacheOn;
static std::map<Thread*, Core*> g_cores;
static Core* g_core;
static Cache<8192, 8> g_l2shared;
static const int g_pageShift = getenv("SM2_PAGES") ? atoi(getenv("SM2_PAGES")) : 20; // 16: as if they were of 64 KB, 20: 1 MB
static const bool g_l2Private = getenv("SM2_L2PRIVATE"); // to know what sharing it costs
#define g_l2 (*g_core->own)
static Ran* g_ranNow;
static bool IsUncached(u32 a)
{
	extern uint8_t g_uncached[1 << 20];
	return g_uncached[a >> 12];
}
static void Touch(u32 a, u32 size, bool write)
{
	for(u32 l = a >> 5; l <= (a + size - 1) >> 5; l++)
	{
		if(g_core->data.Miss(l))
		{
			g_ranNow->miss[write ? M_L1D_WRITE : M_L1D_READ]++;
			if(g_l2.Miss(l)) g_ranNow->miss[write ? M_L2_WRITE : M_L2_READ]++;
		}
	}
	if(g_core->tlb.Miss(a >> g_pageShift)) g_ranNow->miss[M_TLB]++;
}
// Unicorn's own memory hooks break the exclusive accesses (ldrex, strex): the addresses are worked out from
// the decoded instructions instead
struct Access { int base = 0, index = 0, shift = 0; int offset = 0; u32 size = 0; bool write = false, pc = false; };
static Access Decode(u32 a, bool thumb)
{
	static csh cs[2];
	static cs_insn* insn[2];
	if(!cs[0])
		for(int t = 0; t < 2; t++) cs_open(CS_ARCH_ARM, t ? CS_MODE_THUMB : CS_MODE_ARM, &cs[t]), cs_option(cs[t], CS_OPT_DETAIL, CS_OPT_ON), insn[t] = cs_malloc(cs[t]);
	Access r;
	const uint8_t* code = mem + a;
	size_t left = 4;
	uint64_t at_ = a;
	if(!cs_disasm_iter(cs[thumb], &code, &left, &at_, insn[thumb])) return r;
	std::string m = insn[thumb]->mnemonic;
	auto& d = insn[thumb]->detail->arm;
	auto ucReg = [](int g) {
		static const int cap[16] = {ARM_REG_R0, ARM_REG_R1, ARM_REG_R2, ARM_REG_R3, ARM_REG_R4, ARM_REG_R5, ARM_REG_R6, ARM_REG_R7, ARM_REG_R8, ARM_REG_R9, ARM_REG_R10, ARM_REG_R11, ARM_REG_R12, ARM_REG_SP, ARM_REG_LR, ARM_REG_PC};
		static const int own[16] = {UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3, UC_ARM_REG_R4, UC_ARM_REG_R5, UC_ARM_REG_R6, UC_ARM_REG_R7, UC_ARM_REG_R8, UC_ARM_REG_R9, UC_ARM_REG_R10, UC_ARM_REG_R11, UC_ARM_REG_R12, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC};
		for(int i = 0; i < 16; i++) if(cap[i] == g) return own[i];
		return 0;
	};
	u32 bytes = 0;
	for(int i = 0; i < d.op_count; i++)
		if(d.operands[i].type == ARM_OP_REG)
		{
			int g = d.operands[i].reg;
			bytes += g >= ARM_REG_D0 && g <= ARM_REG_D31 ? 8 : g >= ARM_REG_Q0 && g <= ARM_REG_Q15 ? 16 : 4;
		}
	bool push = m.compare(0, 4, "push") == 0 || m.compare(0, 5, "vpush") == 0, pop = m.compare(0, 3, "pop") == 0 || m.compare(0, 4, "vpop") == 0;
	bool many = m.compare(0, 3, "ldm") == 0 || m.compare(0, 3, "stm") == 0 || m.compare(0, 4, "vldm") == 0 || m.compare(0, 4, "vstm") == 0;
	r.write = push || m.compare(0, 2, "st") == 0 || m.compare(0, 3, "vst") == 0;
	if(push || pop) r.base = UC_ARM_REG_SP, r.size = bytes, r.offset = push ? -static_cast<int>(bytes) : 0;
	else if(many)
	{
		r.base = ucReg(d.operands[0].reg), r.size = bytes - 4;
		if(m.find("db") != std::string::npos) r.offset = -static_cast<int>(r.size);
	}
	else if(r.write || m.compare(0, 2, "ld") == 0 || m.compare(0, 3, "vld") == 0)
	{
		for(int i = 0; i < d.op_count; i++)
		{
			auto& o = d.operands[i];
			if(o.type != ARM_OP_MEM) continue;
			r.pc = o.mem.base == ARM_REG_PC;
			r.base = ucReg(o.mem.base), r.index = o.mem.index ? ucReg(o.mem.index) : 0;
			r.shift = o.shift.type == ARM_SFT_LSL ? o.shift.value : o.mem.lshift;
			r.offset = o.mem.disp;
			if(m[0] == 'v') r.size = std::max<u32>(bytes, 4);
			else r.size = m.compare(0, 4, "ldrb") == 0 || m.compare(0, 4, "strb") == 0 || m.compare(0, 5, "ldrsb") == 0 ? 1 : m.compare(0, 4, "ldrh") == 0 || m.compare(0, 4, "strh") == 0 || m.compare(0, 5, "ldrsh") == 0 ? 2 : m.compare(0, 4, "ldrd") == 0 || m.compare(0, 4, "strd") == 0 ? 8 : 4;
		}
	}
	return r;
}
static void OnCode(uc_engine*, uint64_t a, uint32_t size, void*)
{
	if(!g_ranNow) return;
	static std::unordered_map<u32, Access> all(1 << 20);
	static Access* near[1 << 16];
	static u32 nearTag[1 << 16];
	u32 pc = static_cast<u32>(a), slot = pc >> 1 & 0xFFFF;
	if(nearTag[slot] != pc)
	{
		auto it = all.find(pc);
		if(it == all.end()) it = all.emplace(pc, Decode(pc, reg(UC_ARM_REG_CPSR) & 0x20)).first;
		nearTag[slot] = pc, near[slot] = &it->second;
	}
	auto& i = *near[slot];
	if(!i.size) return;
	u32 at_ = i.pc ? (pc + 4) & ~3u : reg(i.base);
	if(i.index) at_ += reg(i.index) << i.shift;
	at_ += i.offset;
	if(IsUncached(at_)) g_ranNow->miss[i.write ? M_UNC_WRITE : M_UNC_READ]++;
	else Touch(at_, i.size, i.write);
}
static std::vector<u32> g_profAt;
static std::map<Thread*, std::unordered_map<u32, Ran>*> g_ran;
static std::unordered_map<u32, Ran>* g_ranCur;
// SM2_CHAINS=<n>, with SM2_CACHE=1: about each n cycles of the game's thread, what its stack holds, as src/profile.cpp
// does on the console (chaines.bin, profil.bin: tree45.py)
static u32 g_chainEach = getenv("SM2_CHAINS") ? atoi(getenv("SM2_CHAINS")) : 0, g_chainTo = 0, g_chainText[2];
static double g_chainCost = 0;
static Ran* g_chainLast;
static std::vector<u32> g_chains, g_chainPcs;
static void Chain(u32 pc)
{
	const u32 sp = reg(UC_ARM_REG_SP), end = std::min(sp + 65536, g_cur->stack + g_cur->stackSize), lr = reg(UC_ARM_REG_LR);
	pc |= reg(UC_ARM_REG_CPSR) >> 5 & 1;
	g_chainPcs.push_back(pc), g_chainPcs.push_back(lr);
	const size_t head = g_chains.size();
	g_chains.insert(g_chains.end(), {0xFFFFFFFF, pc, lr, sp, 0});
	for(u32 a = sp; a < end; a += 4)
	{
		const u32 v = at<u32>(a);
		if((v & 1) && v >= g_chainText[0] && v < g_chainText[1]) g_chains.push_back(a - sp), g_chains.push_back(v), g_chains[head + 4]++;
	}
}
static void OnBlock(uc_engine*, uint64_t a, uint32_t size, void*)
{
	static unsigned n = 0;
	if(g_ranCur)
	{
		if(a >= 0xE0000000 && g_vuNow) g_vuNow->jit += size / 4;
		auto& r = (*g_ranCur)[static_cast<u32>(a)];
		if(!r.count++) r.size = size | (reg(UC_ARM_REG_CPSR) & 0x20 ? 1 : 0);
		if(g_cacheOn)
		{
			g_ranNow = &r;
			if(g_core->tlb.Miss(static_cast<u32>(a) >> g_pageShift)) r.miss[9]++;
			for(u32 l = static_cast<u32>(a) >> 5; l <= (static_cast<u32>(a) + size - 1) >> 5; l++)
				if(g_core->code.Miss(l))
				{
					r.miss[M_L1I]++;
					if(g_l2.Miss(l)) r.miss[M_L2_READ]++, r.miss[8]++;
				}
			static const u32 slice = g_addr["CPS2VM::NextSlice(int)"] & ~1u;
			static Thread* game = nullptr; // the thread that runs the EE
			if(a == slice) game = g_cur;
			if(g_chainEach && g_cur == game)
			{
				auto& last = g_chainLast;
				static u32 lastMiss = 0;
				auto cost = [](const Ran& x) { return (x.miss[M_L1D_READ] + x.miss[M_L1D_WRITE] + x.miss[M_L1I]) * 20 + (x.miss[M_L2_READ] + x.miss[M_L2_WRITE]) * 90; };
				if(last) g_chainCost += cost(*last) - lastMiss; // what the block before it missed in the data
				last = &r, lastMiss = cost(r);
				g_chainCost += size * 0.4;
				if(g_chainCost >= g_chainTo) g_chainTo = g_chainEach / 2 + rand() % g_chainEach, g_chainCost = 0, Chain(static_cast<u32>(a));
			}
		}
	}
	if(!(++n & 63) && now() >= g_quantumEnd) uc_emu_stop(uc);
}
// SM2_PC=n: the last EE program counters before the first one outside of the program and the BIOS
static u32 g_eeState;
static std::deque<std::string> g_pcs;
static void OnEe(uc_engine*, uint64_t a, uint32_t, void* user)
{
	static bool done = false;
	if(user) g_eeState = at<u32>(reg(UC_ARM_REG_R0) + 0x40); // CGenericMipsExecutor::m_context
	if(!g_eeState || done) return;
	u32 pc = at<u32>(g_eeState), ex = at<u32>(g_eeState + 8), epc = at<u32>(g_eeState + 564 + 14 * 4), st = at<u32>(g_eeState + 564 + 12 * 4), ra = at<u32>(g_eeState + 16 + 31 * 16), sp = at<u32>(g_eeState + 16 + 29 * 16);
	char b[260];
	if(!user) { u32 bb = reg(UC_ARM_REG_R0); snprintf(b, sizeof(b), "   block object %08X %08X %08X %08X %08X", at<u32>(bb), at<u32>(bb + 4), at<u32>(bb + 8), at<u32>(bb + 12), at<u32>(bb + 16)); g_pcs.push_back(b); }
	snprintf(b, sizeof(b), "%s pc %08X exc %X epc %08X status %08X ra %08X sp %08X quota %d", user ? "slice" : "block", pc, ex, epc, st, ra, sp, at<int>(g_eeState + 12));
	if(g_pcs.empty() || g_pcs.back() != b) g_pcs.push_back(b);
	if(g_pcs.size() > 400) g_pcs.pop_front();
	if(pc >= 0x005A1E50 && pc < 0x1FC00000)
	{
		done = true;
		for(auto& s : g_pcs) fprintf(stderr, "[EE] %s\n", s.c_str());
		for(u32 p = 0x86000000; p < 0x91000000; p += 4)
			if(at<u32>(p) == 0x40087000 && at<u32>(p + 4) == 0xAF480220) // the BIOS interrupt handler: mfc0 t0,EPC; sw t0,0x220(k0)
				for(int k = -4; k < 4; k++) fprintf(stderr, "[EE] handler %08X: %08X\n", p + k * 4, at<u32>(p + k * 4));
	}
}
static void OnSyscall(uc_engine*, uint64_t, uint32_t, void* name)
{
	if(!g_eeState) return;
	char b[160];
	snprintf(b, sizeof(b), "   %s: exc %X epc %08X pc %08X v1 %08X a0 %08X", static_cast<const char*>(name), at<u32>(g_eeState + 8), at<u32>(g_eeState + 564 + 14 * 4), at<u32>(g_eeState), at<u32>(g_eeState + 16 + 3 * 16), at<u32>(g_eeState + 16 + 4 * 16));
	g_pcs.push_back(b);
}
static u64 g_jitBlocks;
static void OnJitBlock(uc_engine*, uint64_t a, uint32_t size, void*)
{
	g_jitBlocks++;
	u32 o = static_cast<u32>(a) - g_vmBase;
	static int said = 0;
	if(o + size <= g_vmSize && memcmp(g_vmSynced.data() + o, mem + a, size) && said++ < 10)
	{
		fprintf(stderr, "[SIM] STALE CODE: %08X+%X runs without a sceKernelSyncVMDomain after its last write\n", static_cast<u32>(a), size);
		Backtrace(g_cur);
	}
}

static void Shot(const std::string& path)
{
	std::lock_guard<std::mutex> lock(g_screenMutex);
	if(g_screen.empty()) return;
	uint8_t head[54] = {'B', 'M'};
	u32 size = 960 * 544 * 4;
	auto w32 = [&](int o, u32 v) { memcpy(head + o, &v, 4); };
	w32(2, 54 + size), w32(10, 54), w32(14, 40), w32(18, 960), w32(22, static_cast<u32>(-544)), w32(26, 1 | 32 << 16), w32(34, size);
	std::ofstream f(path, std::ios::binary);
	f.write(reinterpret_cast<char*>(head), 54);
	for(u32 p : g_screen)
	{
		u32 q = (p & 0xFF00FF00) | (p & 255) << 16 | (p >> 16 & 255);
		f.write(reinterpret_cast<char*>(&q), 4);
	}
}

//------------------------------------------------------------ pad script, timed by the machine's vertical blanks
struct Step { std::string what; int ms; };
static std::vector<Step> g_steps;
static size_t g_step;
static u64 g_stepEnd;
static u32 g_held, g_sticks = 0x80808080, g_ctr;
static u64 VBlanks() { return at<u64>(g_ctr + 8 * SM2_VBLANKS_INDEX); }
static std::vector<u32> g_jitObjects; // CBasicBlock objects compiled so far
static void OnCompile(uc_engine*, uint64_t, uint32_t, void*) { g_jitObjects.push_back(reg(UC_ARM_REG_R0)); }
static void Profile()
{
	static size_t next = 0;
	static u64 from = 0;
	static std::map<u32, u32> before;
	if(next >= g_profAt.size() || VBlanks() < g_profAt[next]) return;
	if(next)
	{
		// thread id, address, size | thumb, count, then the code itself
		std::ofstream f(g_out + "/prof" + std::to_string(next) + ".bin", std::ios::binary);
		std::ofstream misses;
		if(g_cacheOn) misses.open(g_out + "/prof" + std::to_string(next) + ".miss");
		u32 head[2] = {static_cast<u32>(VBlanks() - from), static_cast<u32>(g_ran.size())};
		f.write(reinterpret_cast<char*>(head), 8);
		for(auto& t : g_ran)
		{
			u32 h[2] = {t.first->id, static_cast<u32>(t.second->size())};
			f.write(reinterpret_cast<char*>(h), 8);
			for(auto& b : *t.second)
			{
				if(g_cacheOn) misses << std::hex << t.first->id << ' ' << b.first << std::dec;
				for(int i = 0; i < 10 && g_cacheOn; i++) misses << ' ' << b.second.miss[i];
				if(g_cacheOn) misses << '\n';
				u32 r[3] = {b.first, b.second.size, b.second.count};
				f.write(reinterpret_cast<char*>(r), 12);
				f.write(reinterpret_cast<char*>(mem + b.first), b.second.size & ~1u);
			}
		}
	}
	if(next && g_chainEach)
	{
		std::ofstream(g_out + "/chaines.bin", std::ios::binary).write(reinterpret_cast<char*>(g_chains.data()), g_chains.size() * 4);
		std::ofstream f(g_out + "/profil.bin", std::ios::binary);
		u32 head[5] = {static_cast<u32>(g_chainPcs.size() / 2)};
		f.write(reinterpret_cast<char*>(head), 20), f.write(reinterpret_cast<char*>(g_chainPcs.data()), g_chainPcs.size() * 4);
	}
	g_chains.clear(), g_chainPcs.clear(), g_chainLast = nullptr;
	g_chainText[0] = g_addr["__executable_start"], g_chainText[1] = g_addr["etext"];
	if(next)
	{
		// code, size, category, first and last address of the blocks the JIT made
		std::ofstream f(g_out + "/prof" + std::to_string(next) + ".jit");
		std::set<u32> objects(g_jitObjects.begin(), g_jitObjects.end());
		for(u32 o : objects)
			if(at<u32>(o + 36) >= 0xE0000000) f << std::hex << at<u32>(o + 24) << ' ' << at<u32>(o + 36) << ' ' << at<u32>(o + 40) << ' ' << at<u32>(o + 20) << ' ' << at<u32>(o + 12) << ' ' << at<u32>(o + 16) << '\n';
	}
	for(auto& v : g_vuStarts)
		if(next) fprintf(stderr, "[VU1] start %04X code %016llX: %u starts, %llu JIT instructions\n", v.first.first, v.first.second, v.second.starts, v.second.jit);
	g_vuStarts.clear(), g_vuNow = nullptr;
	for(auto& t : g_ran) t.second->clear();
	fprintf(stderr, "[SIM] profile: vblank %llu\n", VBlanks());
	if(next)
	{
		// system calls: thread, count per vblank, name, callers
		std::ofstream f(g_out + "/prof" + std::to_string(next) + ".calls");
		for(auto m : {&g_calls, &g_callers})
		{
			std::vector<std::pair<u32, std::pair<u32, std::string>>> v;
			for(auto& c : *m) v.push_back({c.second, c.first});
			std::sort(v.rbegin(), v.rend());
			for(size_t k = 0; k < v.size() && k < 60; k++) f << std::hex << v[k].second.first << std::dec << ' ' << static_cast<double>(v[k].first) / (VBlanks() - from) << ' ' << v[k].second.second << '\n';
			f << '\n';
		}
	}
	g_profiling = next + 1 < g_profAt.size(), g_calls.clear(), g_callers.clear();
	from = VBlanks(), next++;
	static uc_hook hook;
	if(getenv("SM2_CACHE") && next == 1)
	{
		g_cacheOn = true;
		uc_hook_add(uc, &hook, UC_HOOK_CODE, reinterpret_cast<void*>(OnCode), nullptr, 1, 0);
		uc_ctl_flush_tb(uc);
	}
}
static void Play()
{
	static const std::map<std::string, u32> keys = {{"select", 1}, {"start", 8}, {"up", 0x10}, {"right", 0x20}, {"down", 0x40}, {"left", 0x80}, {"l2", 0x100}, {"r2", 0x200}, {"triangle", 0x1000}, {"circle", 0x2000}, {"cross", 0x4000}, {"square", 0x8000}};
	static int shots = 0;
	while(g_step < g_steps.size() && (!g_stepEnd || VBlanks() >= g_stepEnd))
	{
		if(g_stepEnd) g_step++, g_stepEnd = 0, g_held = 0, g_sticks = 0x80808080;
		if(g_step >= g_steps.size()) break;
		auto& s = g_steps[g_step];
		if(s.what == "shot")
		{
			char n[32];
			snprintf(n, sizeof(n), "/s%02d.bmp", shots++);
			Shot(g_out + n);
			fprintf(stderr, "[SIM] %.0f s, vblank %llu: %s\n", now() / 1e6, VBlanks(), n + 1);
			g_step++;
			continue;
		}
		if(s.what.compare(0, 5, "poke ") == 0)
		{
			at<u32>(g_addr.at(s.what.substr(5))) = 1;
			fprintf(stderr, "[SIM] vblank %llu: %s\n", VBlanks(), s.what.c_str());
			g_step++;
			continue;
		}
		std::stringstream ss(s.what);
		std::string k;
		while(std::getline(ss, k, '+'))
		{
			if(keys.count(k)) g_held |= keys.at(k);
			if(k == "lup") g_sticks &= ~0xFF00u;
			if(k == "ldown") g_sticks |= 0xFF00u;
			if(k == "lleft") g_sticks &= ~0xFFu;
			if(k == "lright") g_sticks |= 0xFFu;
		}
		g_stepEnd = VBlanks() + std::max(1, s.ms / 20);
	}
}

int main(int argc, char** argv)
{
	setvbuf(stderr, nullptr, _IOLBF, 4096);
	g_root = argv[3], g_out = argv[4];
	double seconds = argc > 6 ? atof(argv[6]) : 60;
	mem = static_cast<uint8_t*>(mmap(nullptr, 1ull << 32, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE | MAP_NORESERVE, -1, 0));
	uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc);
	uc_ctl_set_cpu_model(uc, UC_CPU_ARM_CORTEX_A9);
	set(UC_ARM_REG_C1_C0_2, 0xF << 20);
	set(UC_ARM_REG_FPEXC, 0x40000000);

	std::ifstream nm(argv[2]);
	std::string line;
	while(std::getline(nm, line))
	{
		std::istringstream s(line);
		std::string a, t, n;
		s >> a >> t;
		std::getline(s, n);
		if(n.size() < 2 || a.size() != 8) continue;
		n.erase(0, 1);
		u32 v = strtoul(a.c_str(), nullptr, 16) & ~1u;
		g_addr[n] = v;
		if(strchr("tTwW", t[0])) g_sym[v] = n;
	}
	std::ifstream ef(argv[1], std::ios::binary);
	std::vector<char> e((std::istreambuf_iterator<char>(ef)), {});
	u32 entry = *reinterpret_cast<u32*>(&e[24]), ph = *reinterpret_cast<u32*>(&e[28]);
	int phn = *reinterpret_cast<uint16_t*>(&e[44]);
	for(int i = 0; i < phn; i++)
	{
		auto p = reinterpret_cast<u32*>(&e[ph + i * 32]);
		if(p[0] != 1) continue;
		memcpy(mem + p[2], &e[p[1]], p[4]);
		MapRange(p[2] & ~0xFFFu, p[5] + (p[2] & 0xFFF), p[6] & 1 ? RX : RW);
		g_imageEnd = std::max(g_imageEnd, p[2] + p[5]);
		if(p[6] & 1) g_textLo = p[2], g_textHi = p[2] + p[5];
		g_ramUsed += p[5];
	}
	Define();
	F["sceCtrlPeekBufferPositive"] = [] { u32 a = arg(1); at<u64>(a) = now(); at<u32>(a + 8) = g_held, at<u32>(a + 12) = g_sticks; R(1); };
	std::ifstream script(argv[5]);
	while(std::getline(script, line))
	{
		if(line.empty()) continue;
		auto c = line.find(':');
		g_steps.push_back({line.substr(0, c), c == std::string::npos ? 0 : atoi(line.c_str() + c + 1)});
	}
	g_ctr = g_addr.at("sm2_ctr");
	// import stubs (0, library, NID, nop) become: svc #n; bx lr
	std::string missing;
	for(auto& a : g_addr)
	{
		if((a.first.compare(0, 3, "sce") && a.first.compare(0, 11, "__vita_soft")) || a.second < g_textLo || a.second >= g_textHi || at<u32>(a.second) != 0 || at<u32>(a.second + 12) != 0xE320F000) continue;
		auto f = F.find(a.first);
		at<u32>(a.second) = 0xEF000000 | static_cast<u32>(g_imports.size()), at<u32>(a.second + 4) = 0xE12FFF1E;
		g_imports.push_back({a.first, f == F.end() ? nullptr : f->second});
		if(f == F.end()) missing += " " + a.first;
	}
	fprintf(stderr, "[SIM] %zu imports; without a stand-in:%s\n", g_imports.size(), missing.c_str());
	at<u32>(EXIT_ADDR) = 0xEF000000 | static_cast<u32>(g_imports.size());
	g_imports.push_back({"<return>", F["<return>"]});
	MapRange(EXIT_ADDR, 0x1000, RX);
	MapRange(GX, 0x10000, RW);

	if(const char* p = getenv("SM2_PROF"))
	{
		std::stringstream ss(p);
		for(std::string n; std::getline(ss, n, ',');) g_profAt.push_back(atoi(n.c_str()));
	}
	uc_hook h[9], sys[3];
	if(!g_profAt.empty()) if(u32 a = g_addr["HostVu1Run(CVpu&, MIPSSTATE&, unsigned char const*, unsigned char*, unsigned int)"]) uc_hook_add(uc, &h[8], UC_HOOK_CODE, reinterpret_cast<void*>(OnVu1), nullptr, a, a);
	if(!g_profAt.empty()) uc_hook_add(uc, &h[7], UC_HOOK_CODE, reinterpret_cast<void*>(OnCompile), nullptr, g_addr.at("CBasicBlock::Compile()"), g_addr.at("CBasicBlock::Compile()"));
	uc_hook_add(uc, &h[0], UC_HOOK_INTR, reinterpret_cast<void*>(OnInterrupt), nullptr, 1, 0);
	uc_hook_add(uc, &h[1], UC_HOOK_MEM_INVALID, reinterpret_cast<void*>(OnBadMemory), nullptr, 1, 0);
	uc_hook_add(uc, &h[2], UC_HOOK_BLOCK, reinterpret_cast<void*>(OnJitBlock), nullptr, 0xE0000000, 0xE7FFFFFF);

	if(getenv("SM2_PC"))
	{
		u32 a = g_addr.at("CEeExecutor::Execute(int)"), b = g_addr.at("CBasicBlock::Execute()");
		const char* names[3] = {"CPS2OS::HandleSyscall()", "CPS2OS::HandleReturnFromException()", "CPS2OS::HandleInterrupt(int)"};
		for(int i = 0; i < 3; i++) if(u32 f = g_addr[names[i]]) uc_hook_add(uc, &sys[i], UC_HOOK_CODE, reinterpret_cast<void*>(OnSyscall), const_cast<char*>(names[i]), f, f);
		uc_hook_add(uc, &h[5], UC_HOOK_CODE, reinterpret_cast<void*>(OnEe), &g_eeState, a, a);
		uc_hook_add(uc, &h[6], UC_HOOK_CODE, reinterpret_cast<void*>(OnEe), nullptr, b, b);
	}
	uc_hook_add(uc, &h[4], UC_HOOK_BLOCK, reinterpret_cast<void*>(OnBlock), nullptr, 1, 0);
	uc_hook sound;
	if(getenv("SM2_SOUND")) { u32 a = g_addr.at("CSH_Vita::Write(short*, unsigned int, unsigned int)"); uc_hook_add(uc, &sound, UC_HOOK_CODE, reinterpret_cast<void*>(OnSound), nullptr, a, a); }
	if(u32 a = g_addr["__cxa_throw"]) uc_hook_add(uc, &h[3], UC_HOOK_CODE, reinterpret_cast<void*>(OnThrow), nullptr, a, a);

	auto mainThread = NewThread("main", entry, g_addr.count("sceUserMainThreadStackSize") ? at<u32>(g_addr["sceUserMainThreadStackSize"]) : 0x40000);
	mainThread->priority = 160;
	StartThread(mainThread, 0, 0, false);
	u64 nextReport = 10000000;
	std::map<std::string, int> profile;
	size_t turn = 0;
	const u64 quantum = getenv("SM2_QUANTUM") ? atoi(getenv("SM2_QUANTUM")) : 3000; // us before another thread runs
	while(now() < seconds * 1e6 && g_step < g_steps.size())
	{
		Play();
		DisplayQueue();
		std::vector<Thread*> all;
		for(auto& t : g_threads)
			if(t.second->started && !t.second->dead) all.push_back(t.second);
		Thread* run = nullptr;
		for(size_t i = 0; i < all.size() && !run; i++)
		{
			auto t = all[(turn + i) % all.size()];
			if(t->wait)
			{
				u32 r = 0;
				bool done = t->wait(r);
				if(!done && t->deadline && now() >= t->deadline) done = true, r = 0x80028005;
				if(!done) continue;
				t->wait = nullptr;
				uc_context_reg_write(t->ctx, UC_ARM_REG_R0, &r);
			}
			run = t;
			turn = (turn + i + 1) % all.size();
		}
		if(!run)
		{
			usleep(200);
			continue;
		}
		g_cur = run;
		if(!g_profAt.empty())
		{
			Profile();
			auto& m = g_ran[run];
			if(!m) m = new std::unordered_map<u32, Ran>(1 << 17);
			g_ranCur = m;
			g_ranNow = nullptr;
			auto& c = g_cores[run];
			if(!c) c = new Core(), c->own = g_l2Private ? new Cache<8192, 8>() : &g_l2shared;
			g_core = c;
		}
		uc_context_restore(uc, run->ctx);
		g_quantumEnd = now() + quantum;
		auto r = uc_emu_start(uc, reg(UC_ARM_REG_PC) | (reg(UC_ARM_REG_CPSR) & 0x20 ? 1 : 0), 0xFFFFFFFC, 0, 0);
		if(r)
		{
			fprintf(stderr, "[SIM] CRASH: %s\n", uc_strerror(r));
			Backtrace(run);
			_Exit(2);
		}
		auto at_ = where(reg(UC_ARM_REG_PC));
		profile[run->name + ": " + (at_.size() > 9 ? at_.substr(9, at_.rfind('+') - 9) : "generated code")]++;
		uc_context_save(uc, run->ctx);
		if(now() >= nextReport)
		{
			nextReport += 10000000;
			fprintf(stderr, "[SIM] %.0f s, vblank %llu, JIT blocks run %llu, threads:", now() / 1e6, VBlanks(), g_jitBlocks);
			for(auto& t : all) fprintf(stderr, " %s%s", t->name.c_str(), t->wait ? "(waits)" : "");
			fputc('\n', stderr);
			if(getenv("SM2_BT")) for(auto& t : all) uc_context_restore(uc, t->ctx), Backtrace(t);
		}
	}
	if(getenv("SM2_RAM")) // the PS2's memory, found through the page table base in r9 of a thread running EE code
	{
		if(u32 vmp = g_addr["sm2_ram"]) std::ofstream(g_out + "/ram.bin", std::ios::binary).write(reinterpret_cast<char*>(mem + at<u32>(vmp)), 32 << 20);
	}
	for(size_t i = g_pcs.size() > 12 ? g_pcs.size() - 12 : 0; i < g_pcs.size(); i++) fprintf(stderr, "[EE] %s\n", g_pcs[i].c_str());
	fprintf(stderr, "[SIM] end at %.0f s, vblank %llu, step %zu of %zu\n", now() / 1e6, VBlanks(), g_step, g_steps.size());
	for(auto& t : g_threads) fprintf(stderr, "[SIM] stack of %-14s %5u of %5u KB used\n", t.second->name.c_str(), StackUsed(t.second) / 1024, t.second->stackSize / 1024);
	std::vector<std::pair<int, std::string>> top;
	for(auto& p : profile) top.push_back({p.second, p.first});
	std::sort(top.rbegin(), top.rend());
	for(size_t i = 0; i < top.size() && i < 25; i++) fprintf(stderr, "[SIM] %6d  %.150s\n", top[i].first, top[i].second.c_str());
	if(g_screenAt) g_screen.assign(g_screenAt, g_screenAt + 960 * 544); // text is drawn into the picture being shown
	Shot(g_out + "/end.bmp");
	fflush(stderr);
	_Exit(0);
}
