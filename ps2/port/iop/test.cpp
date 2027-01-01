// Each translated block against the JIT: same registers, same memory, same hardware accesses, on random states.
// ./test.sh [rounds per block] [seed]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>
#include "AppConfig.h"
#include "BasicBlock.h"
#include "COP_SCU.h"
#include "MA_MIPSIV.h"
#include "MIPS.h"

uint32 (*IopBlockFind(CMIPS&, uint32, uint32))(CMIPS*, uint32);

fs::path CAppConfig::GetBasePath() const { return "obj"; } // wanted by the library, not used

static const uint32 RAM = 0x200000;
static uint64 g_seed = 1;
static uint32 Random()
{
	g_seed ^= g_seed << 13, g_seed ^= g_seed >> 7, g_seed ^= g_seed << 17;
	return static_cast<uint32>(g_seed >> 16);
}

struct SIDE
{
	std::vector<uint8> ram = std::vector<uint8>(RAM + 64), scratch = std::vector<uint8>(0x1000);
	std::vector<uint32> log; // hardware accesses, in order
	uint32 reads = 0, salt = 0;
	CMA_MIPSIV arch{MIPS_REGSIZE_32};
	CCOP_SCU scu{MIPS_REGSIZE_32};
	CMIPS cpu{MEMORYMAP_ENDIAN_LSBF, true};

	SIDE()
	{
		auto& map = *cpu.m_pMemoryMap;
		for(uint32 i = 0; i < 4; i++)
		{
			map.InsertReadMap(i * RAM, i * RAM + RAM - 1, ram.data(), 1 + i);
			map.InsertWriteMap(i * RAM, i * RAM + RAM - 1, ram.data(), 1 + i);
			map.InsertInstructionMap(i * RAM, i * RAM + RAM - 1, ram.data(), 1 + i);
			for(uint32 bit : {0u, 0x80000000u}) cpu.MapPages(bit | i * RAM, RAM, ram.data());
		}
		auto read = [this](uint32 a, uint32) { log.push_back(a); return (a * 0x9E3779B1u) ^ (++reads * 0x85EBCA77u) ^ salt; };
		auto write = [this](uint32 a, uint32 v) { log.push_back(a | 1u << 31), log.push_back(v); return 0u; };
		// everything else is hardware, but the scratchpad (by rising address: CMemoryMap stops at the first that ends after)
		map.InsertReadMap(4 * RAM, 0x1F800000 - 1, read, 8), map.InsertWriteMap(4 * RAM, 0x1F800000 - 1, write, 8);
		map.InsertReadMap(0x1F800000, 0x1F800FFF, scratch.data(), 7), map.InsertWriteMap(0x1F800000, 0x1F800FFF, scratch.data(), 7);
		map.InsertReadMap(0x1F801000, 0x1FFFFFFF, read, 9), map.InsertWriteMap(0x1F801000, 0x1FFFFFFF, write, 9);
		for(uint32 bit : {0u, 0x80000000u}) cpu.MapPages(bit | 0x1F800000, 0x1000, scratch.data());
		cpu.m_pArch = &arch, cpu.m_pCOP[0] = &scu, cpu.m_pAddrTranslator = &CMIPS::TranslateAddress64;
	}
};

int main(int argc, char** argv)
{
	int rounds = argc > 2 ? atoi(argv[2]) : 200;
	if(argc > 3) g_seed = strtoull(argv[3], nullptr, 0) * 0x9E3779B97F4A7C15ull | 1;
	FILE* f = fopen(argv[1], "rb");
	std::vector<uint32> file(1 << 22);
	file.resize(fread(file.data(), 4, file.size(), f)), fclose(f);
	auto a = std::make_unique<SIDE>(), b = std::make_unique<SIDE>();
	std::vector<uint8> noise(RAM);
	for(auto& x : noise) x = Random();
	uint32 blocks = 0, notFound = 0, bad = 0, runs = 0, hardware = 0, loops = 0, syscalls = 0, taken = 0;
	for(size_t o = 0; o + 2 <= file.size();)
	{
		uint32 begin = file[o], count = file[o + 1];
		const uint32* words = &file[o + 2];
		o += 2 + count, blocks++;
		for(auto s : {a.get(), b.get()}) memcpy(s->ram.data(), noise.data(), RAM), memcpy(s->ram.data() + begin, words, count * 4);
		CBasicBlock jit(a->cpu, begin, begin + count * 4 - 4, BLOCK_CATEGORY_PS2_IOP), native(b->cpu, begin, begin + count * 4 - 4, BLOCK_CATEGORY_PS2_IOP);
		g_hostBlockFind = nullptr, jit.Compile();
		g_hostBlockFind = IopBlockFind;
		if(!IopBlockFind(b->cpu, begin, count)) { notFound++; continue; }
		native.Compile();
		bool failed = false;
		for(int round = 0; round < rounds && !failed; round++)
		{
			auto& x = a->cpu.m_State;
			memset(&x, 0, sizeof(x));
			for(int i = 1; i < 32; i++)
			{
				uint32 v = Random();
				switch(Random() % 12)
				{
				case 0: v = v; break;
				case 1: v = v & 0xFF; break;
				case 2: v = static_cast<uint32>(-static_cast<int32>(v & 0xFF)); break;
				case 3: v = 0x1F801000 + (v & 0xFFC); break;                       // hardware
				case 4: v = 0xBF900000 + (v & 0x7FC); break;                       // the sound's
				case 5: v = 0x80000000 | (v & 0x7FFFFC); break;                    // mirrors
				case 6: v = (Random() & 1 ? RAM - 64 : 0) + (v & 0x7C); break;     // both ends of the RAM
				case 7: v = 0x1F800000 + (v & 0xFFC); break;                       // scratchpad
				case 8: v = i > 1 ? x.nGPR[1 + Random() % (i - 1)].nV0 : 0; break; // equal ones, for the branches
				default: v = 0x1000 + (v & 0x1FBFFC) % (RAM - 0x2000); break;
				}
				x.nGPR[i].nV0 = v, x.nGPR[i].nV1 = Random();
			}
			x.nHI[0] = Random(), x.nLO[0] = Random(), x.nHI[1] = Random(), x.nLO[1] = Random();
			x.nCOP0[CCOP_SCU::STATUS] = Random(), x.nCOP0[CCOP_SCU::EPC] = Random();
			x.nPC = begin | (Random() % 4 == 0 ? 0x80000000 : 0);
			x.nDelayedJumpAddr = MIPS_INVALID_PC;
			x.cycleQuota = Random() % 3 ? Random() % (count * 4 + 1) : 100000;
			memcpy(&b->cpu.m_State, &x, sizeof(x));
			for(auto s : {a.get(), b.get()}) s->log.clear(), s->reads = 0;
			a->salt = b->salt = Random();
			const int32 quota = x.cycleQuota;
			// a loop that never ends would only end with its cycles: 100000 of them is enough
			// a jump to the block itself by a register: the JIT goes back to the executor, which runs it again
			const uint32 start = x.nPC;
			do jit.Execute(); while(x.nPC == start && !x.nHasException && x.cycleQuota > 0);
			native.Execute();
			runs++, hardware += !a->log.empty(), loops += quota - x.cycleQuota > static_cast<int32>(count), syscalls += (x.nHasException & 0x7F) == MIPS_EXCEPTION_SYSCALL;
			taken += (x.nPC & 0x7FFFFFFF) != begin + count * 4;
			const bool sameState = !memcmp(&x, &b->cpu.m_State, sizeof(x)), sameLog = a->log == b->log;
			const bool sameRam = !memcmp(a->ram.data(), b->ram.data(), RAM) && a->scratch == b->scratch;
			if(sameState && sameLog && sameRam) continue;
			// a jump to 1, the JIT's mark for "no jump": the PS2 has no instruction there
			if(b->cpu.m_State.nPC == MIPS_INVALID_PC && sameLog && sameRam) continue;
			failed = true, bad++;
			if(bad <= 12)
			{
				printf("%08X (%u instructions), round %d: state %s, hardware %s, memory %s\n", begin, count, round, sameState ? "same" : "DIFFERENT", sameLog ? "same" : "DIFFERENT", sameRam ? "same" : "DIFFERENT");
				auto p = reinterpret_cast<uint32*>(&x), q = reinterpret_cast<uint32*>(&b->cpu.m_State);
				for(size_t i = 0, n = 0; i < sizeof(x) / 4 && n < 4; i++) if(p[i] != q[i]) printf("    word %zu of the state (gpr %d.%d): JIT %08X, translated %08X\n", i, static_cast<int>(i - 4) / 4, static_cast<int>(i) % 4, p[i], q[i]), n++;
			}
			memcpy(b->ram.data(), a->ram.data(), RAM), b->scratch = a->scratch;
		}
	}
	printf("%u blocks, %u without a translation, %u runs: %u blocks DIFFERENT | runs with hardware %u, that looped %u, with a system call %u, that jumped %u\n", blocks, notFound, runs, bad, hardware, loops, syscalls, taken);
	return bad || notFound;
}
