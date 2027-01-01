// The PAL game's own limits, changed while it plays. It compares the numbers of people and cars there are with these
// limits each time it is about to add one: fewer are added, and those that are too many leave as they do when far away.
#include "settings.h"
#include <algorithm>
#include <cstring>

SETTINGS g_settings;
void HostLog(const char*, ...);

namespace
{
	enum : uint32_t
	{
		CARS = 0x5DFCD0,   // there are; then at most (15), at least (10): MAX_ONSCREEN and MIN_ONSCREEN of TRAFFIC_HANDLER
		PEOPLE = 0x5DFD50, // the same for CIVILIAN_HANDLER: 35, 20
		FAR_PLANE = 0x5E57D0,
		FAR_INVERSE = 0x5E57D8,
		FADES = 0x5E5C30,     // by size (5: up to 1, 3, 7, 12, more), then by group (16): {size, near, far, near^2, far^2, 1 / (far^2 - near^2)}
		FADE_COUNT = 21,
		BLOCKS_HIGH = 0x5E5E7C, // the simple blocks of the far city: their distance^2 at most, from above (3000) and from the street (1700)
		BLOCKS_LOW = 0x5E5E80,
	};

	int32_t Get(const uint8_t* ram, uint32_t address)
	{
		int32_t v;
		memcpy(&v, ram + address, 4);
		return v;
	}

	// One of the game's numbers. Its scripts change some of them for a mission: a value that is not the one put here is the
	// game's new choice, and the percentage is of that one.
	struct LIMIT
	{
		uint32_t address;
		int32_t own = -1, put = -1;

		void Apply(uint8_t* ram, int percent)
		{
			const int32_t now = Get(ram, address);
			if(now != put || own < 0) own = now;
			put = own;
			if(own > 0 && percent != 100) put = std::max<int32_t>(1, (own * percent + 50) / 100);
			if(put != now) memcpy(ram + address, &put, 4);
		}
	};
	LIMIT g_limits[] = {{CARS + 4}, {CARS + 8}, {PEOPLE + 4}, {PEOPLE + 8}};
	float g_ownFar = 0, g_putFar = 0;

	float GetFloat(const uint8_t* ram, uint32_t address)
	{
		float v;
		memcpy(&v, ram + address, 4);
		return v;
	}
	void PutFloat(uint8_t* ram, uint32_t address, float v) { memcpy(ram + address, &v, 4); }

	// The game writes this table once, when it starts, and reads it for each thing it is about to draw
	struct FADE
	{
		float size, nearest, farthest, near2, far2, inverse;
	};
	FADE g_fades[FADE_COUNT];
	int g_detail = 0; // percent in the table now; 0: the game's table was not read yet

	// The rooms, the arenas and the theatre are districts of their own: F48I01 (the pizzeria), XB01 to XB08 (Beck's arena),
	// loaded only when the hero goes there. Fights take place in them: they stay as the game made them.
	char g_closed[8] = "";
	bool FindClosed(const uint8_t* ram)
	{
		auto fine = [](uint32_t a) { return a >= 0x100000 && a < 0x1FFFF00 && !(a & 3); };
		auto word = [ram](uint32_t a) { return static_cast<uint32_t>(Get(ram, a)); };
		g_closed[0] = 0;
		uint32_t a = word(0x5E3B70);
		if(!fine(a) || !fine(a = word(a)) || !fine(a = word(a + 32))) return false;
		const uint32_t first = word(a + 4), last = word(a + 8);
		if(!fine(first) || !fine(last) || last < first || last - first > 4 * 64) return false;
		for(a = first; a < last; a += 4)
		{
			const uint32_t part = word(a);
			if(!fine(part) || !word(part + 32)) continue;
			const char* name = reinterpret_cast<const char*>(ram + part);
			if(name[0] != 'X' && name[3] != 'I') continue;
			memcpy(g_closed, name, 7);
			return true;
		}
		return false;
	}

	// Only the scenery is brought nearer. Left as they are, so that nobody vanishes sooner than on the PS2: the things up to
	// 7 m (who has no distance of their own: enemies, 55 m), the passers-by (80 m), the cars and what the scripts of the
	// missions show up to 100 m, and what they show up to 400 m and more (500 m).
	const float NEAREST = 60;
	bool Scenery(int i) { return i == 3 || i == 4 || i == 5 || i == 12 || i == 14 || i == 16 || i == 17 || i == 18; }

	void ApplyDetail(uint8_t* ram, int detail)
	{
		if(!g_detail)
		{
			memcpy(g_fades, ram + FADES, sizeof(g_fades));
			const bool ready = g_fades[0].size == 1 && g_fades[0].nearest == 20 && g_fades[4].farthest == 280 && g_fades[6].farthest == 20 && g_fades[20].nearest == 1e5f;
			if(!ready) return;
			g_detail = 100;
		}
		if(g_detail == detail) return;
		g_detail = detail;
		for(int i = 0; i < FADE_COUNT; i++)
		{
			if(!Scenery(i)) continue;
			FADE f = g_fades[i];
			float k = g_detail / 100.0f;
			if(k < 1) k = f.farthest <= NEAREST ? 1 : std::max(k, NEAREST / f.farthest);
			f.nearest *= k, f.farthest *= k, f.near2 *= k * k, f.far2 *= k * k;
			if(f.near2 != f.far2) f.inverse /= k * k; // (1 when both are the same: no fade)
			memcpy(ram + FADES + i * sizeof(FADE), &f, sizeof(f));
		}
	}
}

void SettingsApply(uint8_t* ram)
{
	PlacesMemory(ram);
	SETTINGS chosen = g_settings;
	if(FindClosed(ram)) chosen = SETTINGS();
	for(int i = 0; i < 4; i++) g_limits[i].Apply(ram, i < 2 ? chosen.cars : chosen.crowd);

	float now;
	memcpy(&now, ram + FAR_PLANE, 4);
	if(now > 0) // a level is there
	{
		if(now != g_putFar) g_ownFar = now;
		g_putFar = chosen.distance > 0 ? std::min<float>(chosen.distance, g_ownFar) : g_ownFar;
		if(g_putFar != now)
		{
			const float inverse = 1.0f / g_putFar;
			memcpy(ram + FAR_PLANE, &g_putFar, 4);
			memcpy(ram + FAR_INVERSE, &inverse, 4);
		}
		const float most = g_putFar * g_putFar;
		if(GetFloat(ram, BLOCKS_HIGH) != std::min(most, 9e6f)) PutFloat(ram, BLOCKS_HIGH, std::min(most, 9e6f));
		if(GetFloat(ram, BLOCKS_LOW) != std::min(most, 2.89e6f)) PutFloat(ram, BLOCKS_LOW, std::min(most, 2.89e6f));
	}
	ApplyDetail(ram, chosen.detail);
}

void SettingsLog(const uint8_t* ram)
{
	HostLog("[CITY] %d cars (%d to %d), %d people (%d to %d); the game wants %d to %d and %d to %d; far plane %d, detail %d%s%s", Get(ram, CARS), Get(ram, CARS + 8), Get(ram, CARS + 4),
	        Get(ram, PEOPLE), Get(ram, PEOPLE + 8), Get(ram, PEOPLE + 4), g_limits[1].own, g_limits[0].own, g_limits[3].own, g_limits[2].own, static_cast<int>(g_putFar), g_detail, g_closed[0] ? ", closed place " : "", g_closed);
}
