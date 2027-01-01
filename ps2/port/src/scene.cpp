// A cutscene that starts behind the loading screen. The game raises the screen, waits for the scene's sound, then starts the
// scene and takes the screen away, but only if g_movie_fade is still 1. A script of the game clears that variable one second
// after the screen is up ("set_g_movie_fade_to_false_god_this_is_retarded"): with a disc that answers later than that, the
// whole scene plays behind CHARGEMENT EN COURS. Here the variable stays at 1 until the scene has started, then goes to 0.
#include "settings.h"
#include <cstring>

void HostLog(const char*, ...);

namespace
{
	enum : uint32_t
	{
		SCREEN = 0x5E244C,  // -> the loading screen: +1E it is up, +1F only a script or a scene takes it away
		STARTED = 0x609264, // the scene with sound that the scripts asked for has started
		VARIABLES = 0x6075BC, // -> the scripts' variables: +12 {name, value} in order of the names, +16 how many
	};
	uint32_t Word(const uint8_t* ram, uint32_t a)
	{
		uint32_t v;
		memcpy(&v, ram + (a & 0x1FFFFFC), 4);
		return v;
	}
	bool Fine(uint32_t a) { return a >= 0x100000 && a < 0x1FFFF00 && !(a & 3); }

	struct VARIABLE
	{
		const char* name;
		uint32_t entry = 0;
		float* Find(uint8_t* ram)
		{
			auto is = [&](uint32_t e) {
				const uint32_t text = Word(ram, e);
				return text >= 0x100000 && text < 0x1FFFF00 && !strcmp(reinterpret_cast<const char*>(ram + text), name);
			};
			const uint32_t table = Word(ram, VARIABLES);
			if(!Fine(table)) return nullptr;
			const uint32_t first = Word(ram, table + 12), count = Word(ram, table + 16);
			if(!Fine(first) || count > 4096) return nullptr;
			if(entry < first || entry >= first + 8 * count || !is(entry))
			{
				entry = 0;
				for(uint32_t i = 0; i < count && !entry; i++)
					if(is(first + 8 * i)) entry = first + 8 * i;
				if(!entry) return nullptr;
			}
			const uint32_t value = Word(ram, entry + 4);
			return Fine(value) ? reinterpret_cast<float*>(ram + value) : nullptr;
		}
	};
	VARIABLE g_fade{"g_movie_fade"}, g_playing{"g_movie_playing"};
	bool g_asked = false, g_held = false;
	unsigned g_frames = 0, g_late = 0;
}

void SceneApply(uint8_t* ram, bool hold)
{
	const uint32_t screen = Word(ram, SCREEN);
	const bool up = Fine(screen) && ram[screen + 0x1E] && ram[screen + 0x1F];
	if(!up && !g_asked) return; // nearly always
	float* fade = g_fade.Find(ram);
	const float* playing = g_playing.Find(ram);
	if(!fade || !playing) return;
	const bool started = Word(ram, STARTED) != 0;
	if(!g_asked)
	{
		if(started || *fade != 1 || *playing != 1) return;
		g_asked = true, g_held = false, g_frames = g_late = 0;
	}
	g_frames++;
	if(up && !started && *playing == 1)
	{
		if(*fade != 0) return;
		if(!g_late) g_late = g_frames;
		if(hold) *fade = 1, g_held = true;
		return;
	}
	if(g_held) *fade = 0;
	HostLog("[SCENE] %s after %u images behind the loading screen, which %s; the game would have left it there after %u", started ? "started" : "given up", g_frames, up ? "STAYED" : "went", g_late);
	g_asked = g_held = false;
}
