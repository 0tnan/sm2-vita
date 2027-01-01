// The places of the big map (pizzeria, shops, flats, Daily Bugle, theatre), on the small one too. PAL game.
// The small map draws every point of a list. While it draws, and only then, that list is one that has these places as
// well: copies of the big map's own icons, in memory that the game never uses. The game's objects are not changed.
#include "settings.h"
#include <cmath>
#include <cstring>

int g_hostPlaces = 0; // option lieux
void HostLog(const char*, ...);

namespace
{
	enum : uint32_t
	{
		HUD = 0x5E2440, WORLD = 0x5E2A90,       // pointers to the game's two main objects
		HUD_SMALL = 12, HUD_BIG = 80,           // in the first one: the two maps
		LIST = 8,                               // small map: first and last + 1 of its points
		PLACES = 4, PLACE_SIZE = 40,            // big map: {-, x, y, z, -, -, sort, icon, -, known}
		ICONS = 16,                             // its icons: 3 sizes of each
		SPARE = 0xE0000, SPARE_SIZE = 0x4000,   // below the game's program: nothing is there
		POINTS_MOST = 128, PLACES_MOST = 14,    // the places come first in the table
		QUAD = 0x80, PIECE = 168, POINT = 36,   // sizes of the game's objects: icon, its one piece, point
		SHOP = 7, FIRST_ICON = 3, LAST_ICON = 8, OTHER = 9,
	};
	const float SIZE = 0.62f;   // the big map's icons are 32 wide, those of the small map 16
	const float DEPTH = 115;    // in front of the map (120 and more), behind the game's own points (up to 102)
	const float EDGE = 500;     // nearer than that, a place out of the map is shown on its edge, as a mission is

	uint8_t* g_ram = nullptr;
	uint32_t g_first = 0, g_last = 0; // the game's list, while it is not the one in use
	bool g_told = false;

	uint32_t Word(uint32_t a) { uint32_t v; memcpy(&v, g_ram + a, 4); return v; }
	float Real(uint32_t a) { float v; memcpy(&v, g_ram + a, 4); return v; }
	template <typename T> void Put(uint32_t a, T v) { static_assert(sizeof(T) == 4); memcpy(g_ram + a, &v, 4); }
	bool Fine(uint32_t a) { return a >= 0x100000 && a < 0x1FF0000 && !(a & 3); }

	uint32_t Map(uint32_t which)
	{
		const uint32_t hud = Word(HUD);
		const uint32_t map = Fine(hud) ? Word(hud + which) : 0;
		return Fine(map) ? map : 0;
	}

	void Back(uint32_t map)
	{
		if(!g_first) return;
		if(Word(map + LIST) == SPARE) Put(map + LIST, g_first), Put(map + LIST + 4, g_last);
		g_first = 0;
	}

	// A copy of an icon: {matrix, ..., class at 76, piece at 92, scale at 116, shown at 120} and its piece {..., 144: depth}
	bool Icon(uint32_t from, uint32_t to)
	{
		if(!Fine(from) || !Fine(Word(from + 92)) || (Word(from + 96) & 0xFFFF) != 1) return false;
		const uint32_t piece = to + QUAD;
		memcpy(g_ram + to, g_ram + from, QUAD);
		memcpy(g_ram + piece, g_ram + Word(from + 92), PIECE);
		Put(to + 92, piece);
		g_ram[to + 120] = 1; // shown
		Put(to + 116, Real(from + 116) / SIZE); // the scale it has: the map asks for 1 and the game applies the difference
		Put(piece + 144, DEPTH);
		return true;
	}

	void Add(uint32_t map, uint32_t big)
	{
		const uint32_t first = Word(map + LIST), last = Word(map + LIST + 4), icons = Word(big), world = Word(WORLD);
		if(!Fine(first) || !Fine(last) || last < first || last - first > 4 * POINTS_MOST || !Fine(icons) || !Fine(world)) return;
		const uint32_t hero = Word(world + 456), body = Fine(hero) ? Word(hero + 48) : 0;
		if(!Fine(body)) return;
		const float x = Real(body + 48), z = Real(body + 56);

		float far[PLACES_MOST];
		int shop = -1;
		for(int i = 0; i < PLACES_MOST; i++)
		{
			const uint32_t p = big + PLACES + PLACE_SIZE * i, icon = Word(p + 28);
			far[i] = Word(p + 24) == 3 && icon >= FIRST_ICON && icon <= LAST_ICON && g_ram[p + 36] ? hypotf(Real(p + 4) - x, Real(p + 12) - z) : -1;
			if(far[i] >= 0 && icon == SHOP && (shop < 0 || far[i] < far[shop])) shop = i;
		}
		uint32_t at = SPARE + 4 * (POINTS_MOST + PLACES_MOST), n = 0;
		for(int i = 0; i < PLACES_MOST; i++)
		{
			const uint32_t p = big + PLACES + PLACE_SIZE * i, icon = Word(p + 28), quad = at + 48;
			if(far[i] < 0 || far[i] > EDGE || !Icon(Word(icons + ICONS + 12 * icon), quad)) continue;
			memset(g_ram + at, 0, 48);
			Put(at, quad);
			memcpy(g_ram + at + 16, g_ram + p + 4, 12);
			Put(at + 28, uint32_t(OTHER));
			g_ram[at + 32] = 1;
			g_ram[at + 34] = icon != SHOP || i == shop; // on the edge: one shop only, the nearest
			Put(SPARE + 4 * n++, at);
			at = quad + QUAD + PIECE;
			at = (at + 15) & ~15;
		}
		static_assert(4 * (POINTS_MOST + PLACES_MOST) + PLACES_MOST * (48 + QUAD + PIECE + 16) < SPARE_SIZE);
		if(!n) return;
		memcpy(g_ram + SPARE + 4 * n, g_ram + first, last - first);
		g_first = first, g_last = last;
		Put(map + LIST, uint32_t(SPARE));
		Put(map + LIST + 4, uint32_t(SPARE + 4 * n + (last - first)));
		if(!g_told) g_told = true, HostLog("[MAP] places of the big map on the small one: %u near", n);
	}
}

void PlacesMemory(uint8_t* ram) { g_ram = ram; }

// From the game's code (ee2c.py, HOOKS): on, before the small map places its points; off, once they are drawn
extern "C" void ee_map_points(int on)
{
	if(!g_ram) return;
	const uint32_t map = Map(HUD_SMALL);
	if(!map) return;
	Back(map);
	const uint32_t big = Map(HUD_BIG);
	if(on && g_hostPlaces && big) Add(map, big);
}
