// The left stick, finer than on the PS2. The game ignores each axis on its own below 0.4, twice: when it reads the pad
// (0x004135BC, with the floats at 0x6670C8) and in the hero's own axes (0x00397174, each has its threshold). The hero
// goes straight on or at 22 degrees at least, nothing in between. Here both thresholds are lowered, and the centre is
// left out for both axes together, so that the direction stays the one of the stick.
#pragma once
#include <cstdint>
#include <cstring>

struct FineStick
{
	static constexpr int CENTRE = 24;         // of 127, at rest below that
	static constexpr float THRESHOLD = 0.02f; // the game's, once lowered
	static constexpr uint32_t USUAL = 0xB2F8BC, HEAP = 0x6C0000, RAM_END = 0x2000000;

	uint32_t axes = USUAL; // of the hero: forward (control 197), then sideways (196)
	uint32_t next = HEAP;
	bool found = false;

	static void Centre(uint8_t& x, uint8_t& y)
	{
		int dx = x - 127, dy = y - 127;
		if(dx * dx + dy * dy < CENTRE * CENTRE) x = y = 127;
	}

	static uint32_t Read(const uint8_t* ram, uint32_t at)
	{
		uint32_t v;
		memcpy(&v, ram + at, 4);
		return v;
	}

	static bool IsThreshold(uint32_t v)
	{
		float mine = THRESHOLD;
		uint32_t bits;
		memcpy(&bits, &mine, 4);
		return v == 0x3ECCCCCD || v == bits; // 0.4
	}

	static bool AreAxes(const uint8_t* ram, uint32_t at)
	{
		return Read(ram, at + 4) == 197 && Read(ram, at + 0x34) == 196 && Read(ram, at) == 1 && Read(ram, at + 0x30) == 1 &&
		       IsThreshold(Read(ram, at + 8)) && IsThreshold(Read(ram, at + 0x38));
	}

	// at every vertical blank, once the game is loaded
	void Apply(uint8_t* ram)
	{
		if(Read(ram, 0x6670C4) != 0x42FE0000) return; // 127.0: another version of the game
		const float pad[2] = {-3.0f, 3.0f};
		memcpy(ram + 0x6670C8, pad, 8);
		if(!AreAxes(ram, axes))
		{
			// somewhere else in the heap: a part of it each time
			found = false;
			uint32_t end = next + 0x10000;
			for(; next < end; next += 4)
				if(Read(ram, next + 4) == 197 && AreAxes(ram, next)) break;
			if(next == end)
			{
				if(next + 0x10000 + 0x40 > RAM_END) next = HEAP;
				return;
			}
			axes = next, next = HEAP;
		}
		found = true;
		const float mine = THRESHOLD;
		memcpy(ram + axes + 8, &mine, 4);
		memcpy(ram + axes + 0x38, &mine, 4);
	}
};
