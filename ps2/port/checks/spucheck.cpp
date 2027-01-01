// Random use of the sound mixer; compiled with the old and the new Iop_SpuBase, both must print the same
// (states of the voices, and the samples). ./spucheck.sh
#include <cstdio>
#include <cstring>
#include <vector>
#include "iop/Iop_SpuBase.h"
using namespace Iop;
static uint32 g_seed;
static uint32 Rand() { g_seed ^= g_seed << 13, g_seed ^= g_seed >> 17, g_seed ^= g_seed << 5; return g_seed; }
static uint64 g_hash = 0xCBF29CE484222325ull;
static void Hash(const void* p, size_t n) { for(size_t i = 0; i < n; i++) g_hash = (g_hash ^ static_cast<const uint8*>(p)[i]) * 0x100000001B3ull; }
int main(int argc, char** argv)
{
	long loud = 0;
	for(uint32 run = 1; run <= 60; run++)
	{
		g_seed = run * 7919;
		std::vector<uint8> ram(0x200000);
		for(size_t a = 0; a < ram.size(); a += 16)
		{
			for(int i = 0; i < 16; i++) ram[a + i] = Rand();
			ram[a] = (Rand() % 5) << 4 | (Rand() % 4 ? 4 + Rand() % 9 : Rand() % 13);
			ram[a + 1] = Rand() % 12 ? 0 : Rand() & 7;
		}
		// silent blocks that repeat themselves, as at the end of the sounds and where Sony's library leaves the voices
		for(int n = 0; n < 64; n++)
		{
			uint8* b = ram.data() + (n < 32 ? 0x5000 + n * 16 : (Rand() % 0x1000) * 16);
			memset(b, 0, 16), b[0] = n % 3 ? 0 : Rand() % 16, b[1] = n % 7 ? 7 : 3;
			if(n % 11 == 10) b[2 + Rand() % 14] = 1; // nearly
		}
		CSpuSampleCache cache;
		CSpuIrqWatcher watcher;
		watcher.Reset();
		CSpuBase spu(ram.data(), ram.size(), &cache, &watcher, run & 1);
		spu.SetBaseSamplingRate(48000);
		spu.SetDestinationSamplingRate(44100);
		spu.SetControl(0x8000 | (run % 3 ? 0x40 : 0) | (run % 4 == 0 ? 0x80 : 0));
		if(run % 4 == 0)
		{
			spu.SetReverbWorkAddressStart(0x1E0000), spu.SetReverbWorkAddressEnd(0x1EFFFE);
			for(int i = 0; i < 32; i++) spu.SetReverbParam(i, CSpuBase::g_reverbParamIsAddress[i] ? (Rand() % 0x7000) * 2 : Rand() & 0x7FFF);
			spu.SetChannelReverbLo(Rand()), spu.SetChannelReverbHi(Rand());
		}
		watcher.SetIrqAddress(run & 1, (Rand() % 0x1000) * 16);
		for(int block = 0; block < 3000; block++)
		{
			for(int n = Rand() % 4; n--;)
			{
				unsigned i = Rand() % 24;
				auto& c = spu.GetChannel(i);
				switch(Rand() % 11)
				{
				case 0: c.volumeLeft <<= Rand() % 5 ? Rand() & 0x3FFF : 0x8000 | (Rand() & 0x207F) | (Rand() & 1 ? 0x6000 : 0); break;
				case 1: c.volumeRight <<= Rand() & 0x3FFF; break;
				case 2: c.pitch = Rand() % 6 ? Rand() % 0x1800 : Rand() % 0x3FFF; spu.OnChannelPitchChanged(i); break;
				case 3: c.adsrLevel <<= static_cast<uint16>(Rand()); break;
				case 4: c.adsrRate <<= static_cast<uint16>(Rand() & 1 ? Rand() : Rand() | 0x1FC0); break;
				case 5: case 6: c.address = (Rand() % 0x1000) * 16, c.repeat = (Rand() % 0x1000) * 16; if(Rand() & 1) spu.SendKeyOn(1 << i); break;
				case 7: spu.SendKeyOff(1 << i); if(Rand() % 3 == 0) spu.SendKeyOn(1 << i), spu.SendKeyOff(1 << i); break;
				case 9: // set off and stopped, at any pitch, there
					c.address = c.repeat = 0x5000 + (Rand() % 32) * 16, c.pitch = Rand() % 3 ? 0x3FFF : Rand() % 0x4000, spu.OnChannelPitchChanged(i);
					if(Rand() % 3 == 0) c.volumeLeft <<= 0, c.volumeRight <<= 0;
					spu.SendKeyOn(1 << i); if(Rand() % 4) spu.SendKeyOff(1 << i); break;
				case 10: // the memory changes
					if(Rand() % 4 == 0)
					{
						
						
						spu.SetTransferMode(0), spu.SetTransferAddress(0x5000 + (Rand() % 30) * 16), spu.WriteWord(Rand() % 2 ? 0x0700 : Rand());
					}
					break;
				case 8: c.repeat = (Rand() % 0x1000) * 16, c.repeatSet = Rand() & 1; break;
				}
			}
			int16 samples[600];
			unsigned size = run % 5 ? 90 : 2 + 2 * (Rand() % 300);
			spu.Render(samples, size);
			for(unsigned i = 0; i < size; i++) loud += samples[i] > 1000;
			Hash(samples, size * 2);
			for(int i = 0; i < 24; i++)
			{
				auto& c = spu.GetChannel(i);
				uint32 v[6] = {static_cast<uint32>(c.volumeLeftAbs), static_cast<uint32>(c.volumeRightAbs), c.adsrVolume, c.repeat, c.status, c.current};
				Hash(v, sizeof(v));
			}
			uint32 e[2] = {spu.GetEndFlags().f, spu.GetIrqPending()};
			Hash(e, sizeof(e));
			if(Rand() % 8 == 0) spu.ClearIrqPending();
			if(Rand() % 50 == 0) spu.ClearEndFlags();
		}
		if(run % 10 == 0) printf("run %u: %016llx, %ld loud samples\n", run, static_cast<unsigned long long>(g_hash), loud);
	}
}
