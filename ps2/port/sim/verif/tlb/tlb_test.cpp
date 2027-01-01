// tlb=1 (bench): what it costs to go from page to page. One line in each page, always the same ones: they stay in the
// first cache, only the translation of the addresses can cost something.
#include <cstdint>
#include <cstdlib>
#include <malloc.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/sysmem.h>
#include <psp2/power.h>
#include <string>
#include "VitaCodeArena.h"

void HostLog(const char*, ...);
extern "C" void tlb_code_start();
asm(R"(
	.text
	.arm
	.align 12
tlb_code_start:
	.rept 512
	subs r0, r0, #1
	bxeq lr
	b . + 4120
	.space 4116
	.endr
	bx lr
	.thumb
	.text
)");
// each block above is 4128 bytes: the next page, and the next line of the first cache. The last of the tour goes back by itself (r0)

static double Data(uint8_t* memory, uint32_t pages, uint32_t clock)
{
	enum { STRIDE = 4096 + 32, STEPS = 200000 };
	uint32_t seed = 12345;
	static uint32_t order[1024];
	for(uint32_t i = 0; i < pages; i++) order[i] = i;
	for(uint32_t i = pages - 1; i > 0; i--)
	{
		seed = seed * 1664525 + 1013904223;
		std::swap(order[i], order[(seed >> 8) % (i + 1)]);
	}
	for(uint32_t i = 0; i < pages; i++) *reinterpret_cast<uint8_t**>(memory + order[i] * STRIDE) = memory + order[(i + 1) % pages] * STRIDE;
	auto at = memory;
	for(uint32_t i = 0; i < 4 * pages; i++) at = *reinterpret_cast<uint8_t* volatile*>(at);
	const uint32_t start = sceKernelGetProcessTimeLow();
	for(uint32_t i = 0; i < STEPS; i++) at = *reinterpret_cast<uint8_t* volatile*>(at);
	return static_cast<double>(sceKernelGetProcessTimeLow() - start) * clock / STEPS;
}

void HostTlbTest()
{
	const uint32_t clock = scePowerGetArmClockFrequency();
	static const uint32_t counts[] = {16, 32, 64, 128, 256, 512};
	enum { BYTES = 4 << 20 };
	struct { const char* name; SceKernelMemBlockType type; uint32_t align; } kinds[] = {
	    {"heap", 0, 0}, {"USER_RW", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0}, {"USER_RW, on 64 KB", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x10000}, {"USER_RW, on 1 MB", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW, 0x100000},
	    {"PHYCONT", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_RW, 0}, {"PHYCONT, on 1 MB", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_RW, 0x100000}, {"CDRAM cached", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_L1WBWA_RW, 0}};
	SceKernelFreeMemorySizeInfo room = {};
	room.size = sizeof(room);
	sceKernelGetFreeMemorySize(&room);
	HostLog("[TLB] free: %d KB, %d KB of the graphics memory, %d KB in one piece", room.size_user / 1024, room.size_cdram / 1024, room.size_phycont / 1024);
	for(auto& k : kinds)
	{
		SceUID uid = -1;
		void* memory = nullptr;
		if(!k.type) memory = memalign(4096, BYTES);
		else
		{
			SceKernelAllocMemBlockOpt opt = {};
			opt.size = sizeof(opt), opt.attr = 4 /* HAS_ALIGNMENT */, opt.alignment = k.align;
			uid = sceKernelAllocMemBlock("tlb", k.type, BYTES, k.align ? &opt : nullptr);
			if(uid < 0 || sceKernelGetMemBlockBase(uid, &memory) < 0) memory = nullptr;
		}
		if(!memory)
		{
			HostLog("[TLB] %s: refused (%08X)", k.name, uid);
			continue;
		}
		std::string line;
		char text[32];
		for(uint32_t n : counts) snprintf(text, sizeof(text), " %u: %.1f", static_cast<unsigned>(n), Data(static_cast<uint8_t*>(memory), n, clock)), line += text;
		HostLog("[TLB] %s at %p, cycles for a read, by number of pages:%s", k.name, memory, line.c_str());
		if(uid >= 0) sceKernelFreeMemBlock(uid);
		else free(memory);
	}
	enum { CODE = 512 * 4128 + 16 };
	const auto original = reinterpret_cast<uint8_t*>(tlb_code_start);
	auto copy = static_cast<uint8_t*>(VitaCodeArena::Alloc(CODE + 4096));
	auto lined = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(copy) + 4095) & ~4095);
	VitaCodeArena::Write(lined, original, CODE);
	for(auto code : {original, lined})
	{
		std::string line;
		char text[32];
		auto run = [code](uint32_t n) { asm volatile("mov r0, %0\n blx %1\n" : : "r"(n), "r"(code) : "r0", "lr", "cc", "memory"); };
		for(uint32_t n : counts)
		{
			enum { TIMES = 400 };
			if(n > 511) n = 511;
			run(n), run(n);
			const uint32_t start = sceKernelGetProcessTimeLow();
			for(int i = 0; i < TIMES; i++) run(n);
			snprintf(text, sizeof(text), " %u: %.1f", static_cast<unsigned>(n), static_cast<double>(sceKernelGetProcessTimeLow() - start) * clock / TIMES / n), line += text;
		}
		HostLog("[TLB] code %s at %p, cycles for a jump, by number of pages:%s", code == original ? "of the program" : "in the block for made code", code, line.c_str());
	}
	VitaCodeArena::Free(copy);
}
