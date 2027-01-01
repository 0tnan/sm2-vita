// What the pages of memory cost on the console (TLB): ./run.sh builds it, starts it in place of the game, brings back mem.txt.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cstdlib>
#include <algorithm>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/io/fcntl.h>
#include <psp2/power.h>
#include <psp2/perf.h>
#include <psp2/sysmodule.h>
#include <psp2/kernel/modulemgr.h>
int _newlib_heap_size_user = 96 * 1024 * 1024;
asm(R"(
	.text
	.arm
	.align 12
code_pages:
	.rept 1023
	b . + 4128
	.space 4124
	.endr
	bx lr
	.space 8192
	.align 5
code_lines:
	.rept 1023
	b . + 32
	.space 28
	.endr
	bx lr
	.align 5
	.thumb
	.text
)");
static char out[16384]; static int len = 0;
static void Log(const char* f, ...) { va_list a; va_start(a, f); len += vsnprintf(out + len, sizeof(out) - len, f, a); va_end(a); }
static uint32_t Now() { return sceKernelGetProcessTimeLow(); }
static double clock_;
static uint32_t sink;
static const int COUNTS[] = {8, 16, 24, 32, 48, 64, 96, 128, 192, 256, 384, 512, 768, 1024, 2048, 4096};
static void Data(const char* what, uint8_t* m, uint32_t bytes, uint32_t step) // one line every step bytes
{
	Log("%-34s", what);
	for(int n : COUNTS)
	{
		if(n * step > bytes) break;
		static uint16_t order[4096];
		for(int i = 0; i < n; i++) order[i] = i;
		uint32_t seed = 4242;
		for(int i = n - 1; i > 0; i--) { seed = seed * 1664525 + 1013904223; std::swap(order[i], order[(seed >> 8) % i]); }
		auto at = [&](int i) { return reinterpret_cast<uint8_t**>(m + i * step + (step > 32 ? (i % (step / 32)) * 32 : 0)); };
		for(int i = 0; i < n; i++) *at(order[i]) = reinterpret_cast<uint8_t*>(at(order[(i + 1) % n]));
		uint8_t* p = reinterpret_cast<uint8_t*>(at(0));
		const int steps = std::max(20000, n * 6);
		for(int i = 0; i < n * 2; i++) p = *reinterpret_cast<uint8_t**>(p);
		const uint32_t start = Now();
		for(int i = 0; i < steps; i++) p = *reinterpret_cast<uint8_t**>(p);
		const double t = Now() - start;
		sink += (uint32_t)p;
		Log(" %d:%.0f", n, t * clock_ / steps);
	}
	Log("\n");
}
// a chain of jumps, one every step bytes, that ends with a return
static void Code(const char* what, uint8_t* m, uint32_t step, bool make)
{
	if(make)
	{
		SceUID vm = sceKernelFindMemBlockByAddr(m, 0);
		sceKernelOpenVMDomain();
		for(int i = 0; i < 1024; i++)
		{
			auto at = [&](int k) { return reinterpret_cast<uint32_t*>(m + k * step + (step > 32 ? (step == 4096 ? (k % 128) * 32 : 0) : 0)); };
			*at(i) = i == 1023 ? 0xE12FFF1E : 0xEA000000 | (((uint32_t)(at(i + 1)) - (uint32_t)at(i) - 8) >> 2 & 0xFFFFFF);
		}
		sceKernelCloseVMDomain();
		sceKernelSyncVMDomain(vm, m, 1024 * step);
	}
	Log("%-34s", what);
	for(int n : COUNTS)
	{
		if(n > 1024) break;
		const int k = 1024 - n;
		auto f = reinterpret_cast<void (*)()>(m + k * step + (step == 4096 ? (k % 128) * 32 : 0));
		const int turns = std::max(4, 20000 / n);
		f(); f();
		const uint32_t start = Now();
		for(int i = 0; i < turns; i++) f();
		const double t = Now() - start;
		Log(" %d:%.0f", n, t * clock_ / (turns * n));
	}
	Log("\n");
}
extern "C" uint8_t code_pages[], code_lines[];
static uint8_t* Block(const char* name, unsigned type, unsigned bytes, unsigned align)
{
	SceKernelAllocMemBlockOpt o = {};
	o.size = sizeof(o); o.attr = 4; o.alignment = align;
	SceUID id = sceKernelAllocMemBlock(name, (SceKernelMemBlockType)type, bytes, align ? &o : nullptr);
	void* p = nullptr;
	if(id < 0 || sceKernelGetMemBlockBase(id, &p) < 0) { Log("%s: %08X\n", name, id); return nullptr; }
	Log("%s at %p\n", name, p);
	return static_cast<uint8_t*>(p);
}
int main()
{
	scePowerSetArmClockFrequency(444);
	sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0);
	clock_ = scePowerGetArmClockFrequency();
	Log("%.0f MHz; cycles for each access\n", clock_);
	enum { B = 20 << 20 };
	uint8_t* heap = static_cast<uint8_t*>(aligned_alloc(4096, B));
	Data("heap, dense", heap, B, 32);
	Data("heap, one a page of 4K", heap, B, 4096);
	Data("heap, one a 64K", heap, B, 65536);
	if(uint8_t* p = Block("rw", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, B, 0)) Data("rw, one a page", p, B, 4096), Data("rw, one a 64K", p, B, 65536);
	if(uint8_t* p = Block("rw 1M", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, B, 1 << 20)) Data("rw aligned 1M, one a page", p, B, 4096), Data("rw aligned 1M, one a 64K", p, B, 65536);
	if(uint8_t* p = Block("phycont", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_RW, 8 << 20, 0)) Data("phycont, one a page", p, 8 << 20, 4096), Data("phycont, one a 64K", p, 8 << 20, 65536);
	if(uint8_t* p = Block("cdram", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, 8 << 20, 0)) Data("cdram (not cached), one a page", p, 8 << 20, 4096), Data("cdram, dense", p, 8 << 20, 32);
	Code("code of the module, one a line", code_lines, 32, false);
	Code("code of the module, one a page", code_pages, 4128, false);
	for(unsigned align : {0u, 1u << 20})
	{
		SceKernelAllocMemBlockOpt o = {}; o.size = sizeof(o); o.attr = 4; o.alignment = align;
		(void)o;
		SceUID id = sceKernelAllocMemBlockForVM("vm", 5 << 20);
		void* p = nullptr;
		if(id < 0 || sceKernelGetMemBlockBase(id, &p) < 0) { Log("vm: %08X\n", id); break; }
		Log("vm at %p\n", p);
		Code("code of a VM block, one a line", static_cast<uint8_t*>(p), 32, true);
		Code("code of a VM block, one a page", static_cast<uint8_t*>(p), 4128, true);
		break;
	}
	{
		int st = 0;
		const SceUID mod = sceKernelLoadStartModule("vs0:sys/external/libperf.suprx", 0, nullptr, 0, nullptr, &st);
		Log("module %08X %d\n", mod, st);
		if(mod < 0) goto out;
		const SceUID self = sceKernelGetThreadId();
		Log("reset %08X\n", scePerfArmPmonReset(self));
		static const uint8_t events[6] = {SCE_PERF_ARM_PMON_CYCLE_COUNT, SCE_PERF_ARM_PMON_INST_RENAME, SCE_PERF_ARM_PMON_ICACHE_STALL, SCE_PERF_ARM_PMON_DCACHE_STALL, SCE_PERF_ARM_PMON_ICACHE_MISS, SCE_PERF_ARM_PMON_DCACHE_MISS};
		for(int i = 0; i < 6; i++) Log("event %02X: %08X\n", events[i], scePerfArmPmonSelectEvent(self, i, events[i]));
		Log("start %08X\n", scePerfArmPmonStart(self));
		uint32_t a[6] = {}, b[6] = {};
		for(int i = 0; i < 6; i++) scePerfArmPmonGetCounterValue(self, i, &a[i]);
		for(int i = 0; i < 100; i++) reinterpret_cast<void (*)()>(code_pages)();
		for(int i = 0; i < 6; i++) Log("%u ", (scePerfArmPmonGetCounterValue(self, i, &b[i]), b[i] - a[i]));
		uint8_t* p = heap;
		for(int i = 0; i < 6; i++) scePerfArmPmonGetCounterValue(self, i, &a[i]);
		for(int i = 0; i < 100000; i++) sink += p[(i * 4253) & (B - 1)];
		for(int i = 0; i < 6; i++) Log("%u ", (scePerfArmPmonGetCounterValue(self, i, &b[i]), b[i] - a[i]));
		Log("\nstop %08X\n", scePerfArmPmonStop(self));
	}
out:
	Log("(%u)\nend\n", sink & 1);
	SceUID f = sceIoOpen("ux0:data/sm2vita/banc/mem.txt", SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0777);
	sceIoWrite(f, out, len); sceIoClose(f);
	sceKernelDelayThread(500000);
	sceKernelExitProcess(0);
	return 0;
}
