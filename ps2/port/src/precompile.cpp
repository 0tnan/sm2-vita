// Compiles a list of blocks met on the computer (blocs.bin: kind, address,
// compiler settings, instructions) so that their code lands in the cache. Only
// used to build the package, in the simulator (../sim/cache.sh).
#include <cstdio>
#include <cstring>
#include <vector>
#include "PS2VM.h"
#include "BasicBlock.h"
#include "ee/VuBasicBlock.h"
#include "ee/EeBasicBlock.h"
#include "block_cache.h"

void HostLog(const char*, ...);

int HostPrecompile(CPS2VM& vm, const char* path)
{
	FILE* f = fopen(path, "rb");
	if(!f) return -1;
	int done = 0, refused = 0;
	uint32 h[4]; // kind (0 IOP, 1 VU0, 2 VU1, 3 EE and its GetCacheExtra() << 4), address, hints, instructions
	std::vector<uint32> code;
	while(fread(h, 4, 4, f) == 4 && h[3] && h[3] <= 0x4000)
	{
		code.resize(h[3]);
		if(fread(code.data(), 4, h[3], f) != h[3]) break;
		uint8* memory[3] = {vm.m_iop->m_ram, vm.m_ee->m_microMem0, vm.m_ee->m_microMem1};
		const uint32 sizes[3] = {PS2::IOP_RAM_SIZE, PS2::MICROMEM0SIZE, PS2::MICROMEM1SIZE};
		uint32 size = h[3] * 4;
		if((h[0] & 15) == 3)
		{
			// the game's own, or what stands for the kernel
			auto& cpu = vm.m_ee->m_EE;
			const bool bios = h[1] >= PS2::EE_BIOS_ADDR && h[1] < PS2::EE_BIOS_ADDR + PS2::EE_BIOS_SIZE;
			if(!bios && (h[1] >= PS2::EE_RAM_SIZE || size > PS2::EE_RAM_SIZE - h[1])) { refused++; continue; }
			memcpy(bios ? vm.m_ee->m_bios + (h[1] - PS2::EE_BIOS_ADDR) : vm.m_ee->m_ram + h[1], code.data(), size);
			CEeBasicBlock block(cpu, h[1], h[1] + size - 4, BLOCK_CATEGORY_PS2_EE);
			block.SetFpRoundingMode(static_cast<Jitter::CJitter::ROUNDINGMODE>(h[0] >> 4 & 0xFF));
			if(h[0] >> 4 & 0x100) block.SetIsIdleLoopBlock();
			block.AddBlockCompileHints(h[2]);
			block.Compile();
			if(++done % 200 == 0) HostBlockFlush();
			continue;
		}
		if(h[0] > 2 || h[1] >= sizes[h[0]] || size > sizes[h[0]] - h[1])
		{
			refused++;
			continue;
		}
		memcpy(memory[h[0]] + h[1], code.data(), size);
		CMIPS& cpu = h[0] == 0 ? vm.m_iop->m_cpu : h[0] == 1 ? vm.m_ee->m_VU0 : vm.m_ee->m_VU1;
		if(h[0] == 0)
		{
			CBasicBlock block(cpu, h[1], h[1] + size - 4, BLOCK_CATEGORY_PS2_IOP);
			block.AddBlockCompileHints(h[2]);
			block.Compile();
		}
		else
		{
			CVuBasicBlock block(cpu, h[1], h[1] + size - 4, BLOCK_CATEGORY_PS2_VU);
			block.AddBlockCompileHints(h[2]);
			block.Compile();
		}
		if(++done % 200 == 0) HostBlockFlush(), HostLog("[CACHE] %d blocks compiled", done);
	}
	fclose(f);
	HostBlockFlush();
	HostLog("[CACHE] finished: %d blocks compiled, %d refused", done, refused);
	return done;
}
