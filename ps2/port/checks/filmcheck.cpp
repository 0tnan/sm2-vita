// The films of the disc (MOVIESP.PAK) by the commands of upstream/Play-vita/Source/ee/IPU.cpp alone, and with IpuPicture.cpp:
// the same pixels and the same registers, picture by picture, in strips of 32 macroblocks as the game asks for them. ./filmcheck.sh
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <string>
#include "ee/IPU.h"
#include "ee/INTC.h"

volatile uint32_t g_hostRescued = 0;
static const uint32 RAM = 0x2000000, IN = 0x1000000, OUT = 0x100000;

static uint32 g_random = 1;
static uint32 Rand() { g_random ^= g_random << 13, g_random ^= g_random >> 17, g_random ^= g_random << 5; return g_random; }

struct MACHINE // what surrounds the IPU: CDMAC and CSubSystem::ExecuteIpu
{
	std::vector<uint8> ram = std::vector<uint8>(RAM + 64), spr = std::vector<uint8>(0x4000);
	CINTC* intc = reinterpret_cast<CINTC*>(calloc(1, 65536));
	CIPU ipu{*intc};
	uint32 at3 = 0, left3 = 0, at4 = 0, left4 = 0, most4 = ~0U;
	unsigned int placed = 0, received = 0;
	MACHINE()
	{
		ipu.Reset();
		ipu.SetDMA3ReceiveHandler([this](const void* data, uint32 qwc) -> uint32 {
			qwc = std::min(qwc, left3);
			memcpy(ram.data() + at3, data, qwc * 16);
			at3 += qwc * 16, left3 -= qwc, received += qwc;
			return qwc;
		});
		ipu.SetDMA3PlaceHandler([this](uint32 size) -> uint8* {
			if(left3 < size / 16) return nullptr;
			uint8* place = ram.data() + at3;
			at3 += size, left3 -= size / 16, placed += size / 16;
			return place;
		});
	}
	void Resume4()
	{
		if(!left4) return;
		uint32 taken = ipu.ReceiveDMA4(at4, std::min(left4, most4), false, ram.data(), spr.data());
		at4 += taken * 16, left4 -= taken;
	}
	void Execute()
	{
		Resume4();
		while(ipu.WillExecuteCommand())
		{
			ipu.ExecuteCommand();
			if(ipu.IsCommandDelayed() || ipu.HasPendingOUTFIFOData()) break;
			if(!ipu.WillExecuteCommand() || !(ipu.TakeRetry() || left4)) break;
			Resume4();
		}
		if(ipu.HasPendingOUTFIFOData()) ipu.FlushOUTFIFOData();
		ipu.FinishPicture();
	}
	// one picture as the game's library asks for it: false if it does not come to its end
	bool Picture(const uint8* data, uint32 size, uint32 pixels, bool isRgba16, uint32 seed, bool isCut)
	{
		auto save = g_random;
		g_random = seed;
		memset(ram.data() + OUT, 0x55, pixels * 4);
		memset(ram.data() + IN, 0, size + 64);
		memcpy(ram.data() + IN, data + 1, size - 1);
		ipu.SetRegister(CIPU::IPU_CTRL, 0x40000000);
		ipu.SetRegister(CIPU::IPU_CTRL, data[0] << 16);
		at4 = IN, left4 = (size + 15) / 16, at3 = OUT, left3 = 0;
		uint32 all = pixels * (isRgba16 ? 2 : 4) / 16, given = 0;
		if(isCut && (Rand() & 1)) ipu.SetRegister(CIPU::IPU_CMD, 0x90000000 | (Rand() % 256 << 16) | (Rand() % 128)), Execute(); // SETTH
		else ipu.SetRegister(CIPU::IPU_CMD, 0x90000000), Execute();
		ipu.SetRegister(CIPU::IPU_CMD, 0x10000000 | (isRgba16 ? 0x08000000 : 0) | (1 << 16) | ((data[0] & 4) ? 0x01000000 : 0));
		ipu.CountTicks(2000);
		bool isDone = false;
		for(int turns = 0; turns < 20000 && !isDone; turns++)
		{
			most4 = isCut ? 1 + Rand() % 20 : ~0U;
			if(!left3 && given < all)
			{
				left3 = std::min(all - given, isCut ? 1 + Rand() % 4000 : 0x800);
				given += left3;
			}
			Execute();
			isDone = !(ipu.GetRegister(CIPU::IPU_CTRL) & 0x80000000);
		}
		g_random = save;
		return isDone;
	}
};

int main(int argc, char** argv)
{
	FILE* f = fopen(argv[1], "rb");
	long base = 1770464L * 2048, only = argc > 2 ? atol(argv[2]) : 0;
	const int threads = argc > 3 ? atoi(argv[3]) : 2, step = argc > 4 ? atoi(argv[4]) : 1;
	static const long films[] = {0x800, 0x3308000, 0x369b800, 0x3ad2800, 0x5cd0800, 0xad04000, 0xc8d7800, 0xea36800};
	uint8 head[16];
	fseek(f, base + films[only], SEEK_SET);
	fread(head, 1, 16, f);
	uint32 size = *reinterpret_cast<uint32*>(head + 4), count = *reinterpret_cast<uint32*>(head + 12);
	uint32 pixels = *reinterpret_cast<uint16*>(head + 8) * *reinterpret_cast<uint16*>(head + 10);
	std::vector<uint8> film(size + 64);
	fread(film.data(), 1, size, f);
	fclose(f);
	auto old = new MACHINE, fresh = new MACHINE;
	uint32 ahead[3] = {}, badPlaces = 0;
	uint32 pictures = 0, bad = 0, badRegs = 0, unfinished = 0, flags[256] = {};
	double ms[2] = {};
	uint32 at = 0;
	for(uint32 n = 0; at + 4 < size; n++)
	{
		uint32 end = at;
		while(end + 4 <= size && !(film[end] == 0 && film[end + 1] == 0 && film[end + 2] == 1 && film[end + 3] == 0xB0)) end++;
		if(end + 4 > size) break;
		end += 4;
		if(n % step == 0)
		{
			for(int mode = 0; mode < 3; mode++) // as the game does; cut anywhere; 16 bits and cut
			{
				if(mode && (n / step) % 4 != mode) continue;
				bool ok[2];
				uint32 seed = n * 2654435761u + 1;
				for(int k = 0; k < 2; k++)
				{
					g_hostVideoThreads = k ? threads : -1;
					auto start = std::chrono::steady_clock::now();
					ok[k] = (k ? fresh : old)->Picture(film.data() + at, end - at, pixels, mode == 2, seed, mode != 0);
					if(!mode) ms[k] += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
				}
				pictures++;
				if(!ok[0] || !ok[1]) unfinished++;
				if(memcmp(old->ram.data() + OUT, fresh->ram.data() + OUT, pixels * 4)) bad++;
				// where the next command reads: what was sent less what is still in the FIFO. How much is held ahead depends on the transfers only
				auto place = [](MACHINE* m) { uint32 bp = m->ipu.GetRegister(CIPU::IPU_BP); return (m->at4 - IN) * 8 - ((((bp >> 8) & 0xF) + ((bp >> 16) & 3)) * 128 - (bp & 0x7F)); };
				if(old->at4 != fresh->at4) ahead[mode]++;
				if(place(old) != place(fresh)) badPlaces++;
				if(ok[0] != ok[1] || old->at3 != fresh->at3 || old->left3 != fresh->left3 || (!mode && (old->at4 != fresh->at4 || old->ipu.GetRegister(CIPU::IPU_BP) != fresh->ipu.GetRegister(CIPU::IPU_BP))) || (old->ipu.GetRegister(CIPU::IPU_CTRL) & ~0xF) != (fresh->ipu.GetRegister(CIPU::IPU_CTRL) & ~0xF) || old->ipu.GetRegister(CIPU::IPU_TOP) != fresh->ipu.GetRegister(CIPU::IPU_TOP)) badRegs++;
			}
			flags[film[at]]++;
		}
		if(argc > 5 && n == static_cast<uint32>(atoi(argv[5]))) { FILE* o = fopen("film.rgba", "wb"); fwrite(fresh->ram.data() + OUT, 1, pixels * 4, o); fclose(o); }
		at = end;
	}
	std::string kinds;
	for(int i = 0; i < 256; i++) if(flags[i]) kinds += " " + std::to_string(i) + " x" + std::to_string(flags[i]);
	printf("film %ld: %u pictures compared (%u in the film), %u with other pixels, %u with other registers, %u elsewhere in the data (held ahead otherwise: %u as in the game, %u and %u cut), %u unfinished | placed %u %%, by the old way %u | ms: old %.2f new %.2f | flags%s\n", only, pictures, count, bad, badRegs, badPlaces, ahead[0], ahead[1], ahead[2], unfinished,
	       static_cast<unsigned>(100ull * fresh->placed / std::max(1u, fresh->placed + fresh->received)), fresh->received / 64, ms[0] / std::max(1u, pictures) , ms[1] / std::max(1u, pictures), kinds.c_str());
	return bad || badRegs || badPlaces;
}
