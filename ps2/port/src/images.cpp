// What each image costs, and what goes on during the slow ones.
// The thread that watches comes about each millisecond. It notes what every thread is doing (Sm2Probe.h), whether the GPU has
// work, and where the game is: the translated code keeps the game's stack pointer in the state of the EE at each call, and the
// return addresses are in the game's stack, as the original program puts them there. Nothing is asked of the other threads.
#include <algorithm>
#include <string>
#include <vector>
#include <cstring>
#include <cstdio>
#include <psp2/kernel/processmgr.h>
#include "images.h"
#include "block_cache.h"
#include "Sm2Probe.h"

void HostLog(const char*, ...);
extern uint8* g_hostEeRam;
extern "C"
{
	struct ee_entry
	{
		uint32_t addr;
		void* fn;
		uint32_t at, kind;
	};
	extern const ee_entry ee_entries[];
	extern const unsigned ee_nentries;
	extern const uint32_t ee_text_lo, ee_text_hi;
}

volatile int g_hostCityOff = 0, g_hostVariant = 0;
const char* g_hostVariantName = "WITHOUT the city";

uint32_t g_hostSlowMs = 100; // such an image is a slow one (option lent)
namespace
{
	enum
	{
		DEPTH = 24,    // calls inside one another that are looked at
		SAMPLES = 160, // of the game's stack for one image
		LONGEST = 600, // ms: longer ones count as that long, and a pause of the game is not an image
	};

	//----------------------------------------------------------- where the game is

	struct FUNCTION
	{
		uint32 start;
		uint16 size = 0, ra = 0; // of its frame; where it keeps its return address there
		bool known = false;
	};
	std::vector<FUNCTION> g_functions;
	const volatile uint32* g_stack = nullptr;

	uint32 Word(uint32 at) { return *reinterpret_cast<const volatile uint32*>(g_hostEeRam + (at & 0x1FFFFFC)); }
	bool IsCall(uint32 ra)
	{
		if((ra & 3) || ra < ee_text_lo + 8 || ra >= ee_text_hi) return false;
		const uint32 w = Word(ra - 8);
		return (w >> 26) == 3 || (w & 0xFC1FFFFF) == 0x0000F809; // jal, jalr ra
	}
	int Find(uint32 at)
	{
		auto it = std::upper_bound(g_functions.begin(), g_functions.end(), at, [](uint32 a, const FUNCTION& f) { return a < f.start; });
		return static_cast<int>(it - g_functions.begin()) - 1;
	}
	const FUNCTION& Frame(int f)
	{
		auto& it = g_functions[f];
		if(it.known) return it;
		for(uint32 a = it.start, end = a + 48 * 4; a < end; a += 4)
		{
			const uint32 w = Word(a);
			if((w >> 16) == 0x27BD && (w & 0x8000) && !it.size) it.size = 0x10000 - (w & 0xFFFF);
			if((w >> 16) == 0xFFBF && it.size) { it.ra = w & 0xFFFF; break; }
			if((w >> 26) == 3 || w == 0x03E00008) break;
		}
		if(!it.ra && (Word(it.start) >> 16) != 0xFFBF && it.size)
		{
			bool zero = false; // kept at the very start of its frame?
			for(uint32 a = it.start, end = a + 48 * 4; a < end && !zero; a += 4) zero = Word(a) == 0xFFBF0000;
			if(!zero) it.size = 0;
		}
		it.known = true;
		return it;
	}

	// The functions the game is in, from the innermost one that has called another. Each return address must be where the
	// function called keeps it, just above the frames already seen: what earlier calls left in the stack is not taken.
	int Walk(uint16* chain)
	{
		if(!g_stack || !g_hostEeRam) return 0;
		uint32 sp = *g_stack;
		if(sp & 7 || sp < 0x100000 || sp >= 0x2000000 - 1024) return 0;
		int n = 0, current = -1;
		bool exact = true; // sp is where the frame of the current function starts
		for(uint32 a = sp, end = sp + 768; a < end && n < DEPTH; a += 8)
		{
			const uint32 ra = Word(a);
			if(IsCall(ra) && !Word(a + 4))
			{
				const uint32 call = Word(ra - 8), target = (call & 0x3FFFFFF) << 2;
				const bool direct = (call >> 26) == 3;
				const int callee = direct ? Find(target) : current, in = Find(ra);
				if(in < 0 || (direct && (callee < 0 || g_functions[callee].start != target || (current >= 0 && callee != current)))) goto no;
				if(callee >= 0)
				{
					const auto& frame = Frame(callee);
					if(!frame.size || a < sp + frame.ra || (exact && a != sp + frame.ra)) goto no;
					if(current < 0) chain[n++] = callee;
					sp = a - frame.ra + frame.size, exact = true;
				}
				else
					sp = a + 8, exact = false;
				if(n == DEPTH) break;
				chain[n++] = current = in;
				if(sp >= 0x2000000 - 1024) break;
				end = sp + 768;
				const auto& next = Frame(in);
				a = (exact && next.size ? sp + next.ra : sp) - 8;
				continue;
			}
		no:
			if(exact && current >= 0) break;
		}
		return n;
	}

	//----------------------------------------------------------- one image

	const char* const g_stageNames[] = {"emu", "vif1", "vif2", "gs", "gpu"};
	enum { STAGES = 5 };
	struct IMAGE
	{
		uint32 ms;
		uint16 zones[HOST_THREADS][EMU_ZONES];
		uint16 ticks, gpu, samples;
		bool off;
		uint32 vertices, draws, textures, textureBytes, models, emptied, dropped, compiled, asked;
		uint16 chains[SAMPLES][DEPTH];
		uint8 depth[SAMPLES];

		float Busy(int stage) const
		{
			if(!ticks) return 0;
			uint32 idle = 0;
			if(stage == 4) return static_cast<float>(gpu) * ms / ticks;
			if(stage == 0) for(int z = EMU_WAIT_VIF; z <= EMU_WAIT_IOP; z++) idle += zones[HOST_EMU][z];
			if(stage == 1) idle = zones[HOST_VIF][VIF_IDLE];
			if(stage == 2) idle = zones[HOST_VIF2][VIF_IDLE];
			if(stage == 3) idle = zones[HOST_GS][GS_IDLE] + zones[HOST_GS][GS_WAIT_GPU];
			return static_cast<float>(ticks - idle) * ms / ticks;
		}
	};
	IMAGE g_image, g_worst[3];
	struct TOTAL // of the images in the city, with it and without
	{
		uint32 images, watched, ms[LONGEST + 1], longest[STAGES];
		double busy[STAGES], slowBusy[STAGES], sum, watchedSum, longestSum, slowSum;
		uint32 slow, slowWatched, samples, slowSamples;
		std::vector<uint32> in, slowIn, top; // samples in each function and what it calls; in it alone
	};
	TOTAL g_totals[2];
	CGSH_Gxm::STATS g_before;
	uint32 g_shown = 0, g_skip = 0, g_modelsBefore = 0, g_emptiedBefore = 0, g_droppedBefore = 0, g_compiledBefore = 0, g_askedBefore = 0;
	bool g_inGame = false;

	void Clear(IMAGE& i)
	{
		memset(&i, 0, offsetof(IMAGE, chains));
		i.off = g_hostCityOff || g_hostVariant;
	}

	void Add(IMAGE& i, const CGSH_Gxm::STATS& s)
	{
		i.vertices += s.vertices - g_before.vertices, i.draws += s.draws - g_before.draws, i.textures += s.texUploads - g_before.texUploads, i.textureBytes += s.texBytes - g_before.texBytes;
	}

	// each function once for each sample
	void Count(const IMAGE& i, std::vector<uint32>& in, std::vector<uint32>* top)
	{
		for(uint32 s = 0; s < i.samples; s++)
		{
			for(int k = 0; k < i.depth[s]; k++)
				if(std::find(i.chains[s], i.chains[s] + k, i.chains[s][k]) == i.chains[s] + k) in[i.chains[s][k]]++;
			if(top && i.depth[s]) (*top)[i.chains[s][0]]++;
		}
	}

	std::string Largest(const std::vector<uint32>& in, uint32 all, uint32 most, float least)
	{
		std::vector<std::pair<uint32, uint32>> list;
		for(uint32 f = 0; f < in.size(); f++)
			if(in[f] && in[f] >= all * least) list.emplace_back(in[f], f);
		std::sort(list.rbegin(), list.rend());
		if(list.size() > most) list.resize(most);
		std::string line;
		for(auto& it : list)
		{
			char text[32];
			snprintf(text, sizeof(text), " %06X %.1f", g_functions[it.second].start, it.first * 100.0 / std::max(1u, all));
			line += text;
		}
		return line;
	}

	void Finish()
	{
		auto& i = g_image;
		// the first ones after a change are made of both
		if(g_skip) { g_skip--; return; }
		if(!i.off && i.ticks) g_inGame = i.vertices >= 20000;
		if(!g_inGame) return;
		auto& t = g_totals[i.off];
		const uint32 ms = std::min<uint32>(i.ms, LONGEST);
		t.images++, t.ms[ms]++, t.sum += ms;
		if(ms >= g_hostSlowMs) t.slow++;
		// shown while this thread was away: only its length is known
		if(i.ticks * 8u < ms) return;
		t.watched++, t.watchedSum += ms;
		float longest = 0;
		int which = 0;
		for(int s = 0; s < STAGES; s++)
		{
			const float b = std::min<float>(i.Busy(s), LONGEST);
			t.busy[s] += b;
			if(ms >= g_hostSlowMs) t.slowBusy[s] += b;
			if(b > longest) longest = b, which = s;
		}
		t.longest[which]++, t.longestSum += longest;
		Count(i, t.in, &t.top), t.samples += i.samples;
		if(ms >= g_hostSlowMs) t.slowWatched++, t.slowSum += ms, Count(i, t.slowIn, nullptr), t.slowSamples += i.samples;
		// the worst of these five seconds
		auto least = std::min_element(std::begin(g_worst), std::end(g_worst), [](const IMAGE& a, const IMAGE& b) { return a.ms < b.ms; });
		if(i.ms > least->ms) *least = i;
	}

	float Low(const TOTAL& t, float part) // images/s of the slowest ones
	{
		const uint32 wanted = std::max<uint32>(1, static_cast<uint32>(t.images * part + 0.5f));
		uint32 n = 0;
		double sum = 0;
		for(int ms = LONGEST; ms > 0 && n < wanted; ms--)
		{
			const uint32 k = std::min(t.ms[ms], wanted - n);
			n += k, sum += static_cast<double>(k) * ms;
		}
		return sum ? static_cast<float>(n * 1000 / sum) : 0;
	}
	uint32 Half(const TOTAL& t)
	{
		uint32 n = 0;
		for(int ms = 0; ms <= LONGEST; ms++)
			if((n += t.ms[ms]) * 2 >= t.images) return ms;
		return LONGEST;
	}
}

void ImagesStart(const volatile uint32* gameStack)
{
	void* last = nullptr;
	for(unsigned k = 0; k < ee_nentries; k++)
	{
		if(ee_entries[k].at || ee_entries[k].fn == last) continue;
		last = ee_entries[k].fn;
		g_functions.push_back({ee_entries[k].addr});
	}
	std::sort(g_functions.begin(), g_functions.end(), [](const FUNCTION& a, const FUNCTION& b) { return a.start < b.start; });
	for(auto& t : g_totals) t.in.resize(g_functions.size()), t.slowIn.resize(g_functions.size()), t.top.resize(g_functions.size());
	g_stack = gameStack;
	Clear(g_image);
	HostLog("[IMAGES] %u functions of the game", static_cast<unsigned>(g_functions.size()));
}

// the GPU's time in each of its scenes, every 5 s
struct SCENE_TIME { uint32 kind, ticks; };
static SCENE_TIME g_sceneTimes[24];
static uint32 g_sceneTicks = 0, g_sceneImages = 0;
static void TickScene(uint32 kind)
{
	for(auto& s : g_sceneTimes)
	{
		if(s.ticks && s.kind != kind) continue;
		s.kind = kind, s.ticks++;
		return;
	}
}
static void LogScenes()
{
	const uint32 images = g_hostShownCount - g_sceneImages;
	if(images && g_sceneTicks)
	{
		std::sort(std::begin(g_sceneTimes), std::end(g_sceneTimes), [](const SCENE_TIME& a, const SCENE_TIME& b) { return a.ticks > b.ticks; });
		std::string line;
		char text[48];
		for(auto& s : g_sceneTimes)
		{
			if(!s.ticks || line.size() > 400) break;
			if(s.kind == ~0u) snprintf(text, sizeof(text), " screen");
			else snprintf(text, sizeof(text), " %06X (%u wide)", static_cast<unsigned>((s.kind & 0xFFFFFF) << 8), static_cast<unsigned>(s.kind >> 24) * 64);
			line += text;
			snprintf(text, sizeof(text), " %.1f %%", s.ticks * 100.0f / g_sceneTicks), line += text;
		}
		HostLog("[GPU] %u images, share of the time in each picture it draws:%s", static_cast<unsigned>(images), line.c_str());
	}
	memset(g_sceneTimes, 0, sizeof(g_sceneTimes)), g_sceneTicks = 0, g_sceneImages = g_hostShownCount;
}

void ImagesTick(const CGSH_Gxm& gs)
{
	auto& i = g_image;
	static uint32 count = 0;
	const uint32 end = g_hostShownCount;
	if(end - count > HOST_SHOWN / 2) count = end - 1, g_shown = 0; // away for too long: start again
	for(; count != end; count++)
	{
		const uint32 shown = g_hostShownTimes[count % HOST_SHOWN];
		const auto& s = gs.GetStats();
		const uint32 models = g_hostModelsMade, emptied = g_hostStoresEmptied, dropped = g_hostContentsDropped, compiled = HostBlockStats().added, asked = g_hostAsked;
		i.ms = (shown - g_shown + 500) / 1000;
		Add(i, s);
		i.models = models - g_modelsBefore, i.emptied = emptied - g_emptiedBefore, i.dropped = dropped - g_droppedBefore, i.compiled = compiled - g_compiledBefore, i.asked = asked - g_askedBefore;
		if(g_shown) Finish();
		g_before = s, g_modelsBefore = models, g_emptiedBefore = emptied, g_droppedBefore = dropped, g_compiledBefore = compiled, g_askedBefore = asked;
		g_shown = shown;
		const bool off = i.off;
		Clear(i);
		if(i.off != off) g_skip = 4;
	}
	i.ticks++;
	for(int t = 0; t < HOST_THREADS; t++) i.zones[t][g_hostZone[t].zone]++;
	if(g_hostGpuDone)
	{
		const uint32 done = g_hostGpuDone[1], given = g_hostScenes;
		if(done != given || g_hostGpuDone[0] != g_hostImages) i.gpu++;
		// the scene it is at; without any, the picture for the screen is what is left
		if(done != given) TickScene(g_hostSceneKind[(done + 1) % HOST_SCENES]);
		else if(g_hostGpuDone[0] != g_hostImages) TickScene(~0u);
		g_sceneTicks++;
	}
	if(i.ticks % 3 == 0 && g_hostZone[HOST_EMU].zone == EMU_EE && i.samples < SAMPLES)
		if(int n = Walk(i.chains[i.samples])) i.depth[i.samples++] = n;
}

void ImagesLog(const CGSH_Gxm::STATS& fetched)
{
	Add(g_image, fetched);
	g_before = {}; // they start again from nothing
	LogScenes();
	for(int off = 0; off < 2; off++)
	{
		auto& t = g_totals[off];
		if(!t.images) continue;
		HostLog("[IMAGES] %s, since the start: %u images, %.1f images/s; the slowest 1 %%: %.1f, 5 %%: %.1f; half of them under %u ms, %u over %d ms", off ? g_hostVariantName : "with the city",
		        t.images, t.images * 1000 / t.sum, Low(t, 0.01f), Low(t, 0.05f), Half(t), t.slow, static_cast<int>(g_hostSlowMs));
		std::string line;
		char text[96];
		for(int s = 0; s < STAGES; s++) snprintf(text, sizeof(text), " %s %.1f (%u %%)", g_stageNames[s], t.busy[s] / std::max(1u, t.watched), t.longest[s] * 100 / std::max(1u, t.watched)), line += text;
		snprintf(text, sizeof(text), ", the longest one %.1f of %.1f", t.longestSum / std::max(1u, t.watched), t.watchedSum / std::max(1u, t.watched)), line += text;
		if(t.slowWatched)
		{
			line += " | slow ones:";
			for(int s = 0; s < STAGES; s++) snprintf(text, sizeof(text), " %s %.1f", g_stageNames[s], t.slowBusy[s] / t.slowWatched), line += text;
			snprintf(text, sizeof(text), " of %.1f", t.slowSum / t.slowWatched), line += text;
		}
		HostLog("[IMAGES] ms of work for an image (times it is the longest):%s", line.c_str());
	}
	std::sort(std::begin(g_worst), std::end(g_worst), [](const IMAGE& a, const IMAGE& b) { return a.ms > b.ms; });
	for(auto& i : g_worst)
	{
		if(i.ms < g_hostSlowMs) continue;
		std::string line;
		char text[96];
		static const char* const emu[EMU_ZONES] = {"other", "EE", "OS", "IOP", "SPU", "IPU", "DMA", "VIF", "wait-vif", "wait-gs", "wait-time", "wait-iop"};
		static const char* const gsNames[GS_ZONES] = {"idle", "commands", "vertices", "upload", "texture", "present", "wait-gpu"};
		for(int s = 0; s < STAGES; s++)
		{
			snprintf(text, sizeof(text), "%s %s %.0f", s ? " |" : "", g_stageNames[s], i.Busy(s)), line += text;
			if(s != 0 && s != 3) continue;
			const int thread = s ? HOST_GS : HOST_EMU, zones = s ? static_cast<int>(GS_ZONES) : static_cast<int>(EMU_ZONES);
			for(int z = 0; z < zones; z++)
				if(i.zones[thread][z] * 20 >= i.ticks) snprintf(text, sizeof(text), "%s%s %.0f", z ? " " : " ", s ? gsNames[z] : emu[z], static_cast<float>(i.zones[thread][z]) * i.ms / i.ticks), line += text;
		}
		HostLog("[SLOW] %u ms%s:%s | %u vertices, %u draws, %u textures (%u KB), %u models made, %u areas of the store taken back, textures dropped %u, %u blocks compiled, %u KB asked from the disc", i.ms, i.off ? " WITHOUT the city" : "",
		        line.c_str(), i.vertices, i.draws, i.textures, i.textureBytes / 1024, i.models, i.emptied, i.dropped, i.compiled, i.asked);
		std::vector<uint32> in(g_functions.size());
		Count(i, in, nullptr);
		if(i.samples) HostLog("[SLOW] game, %% of %u samples:%s", i.samples, Largest(in, i.samples, 26, 0.12f).c_str());
	}
	for(auto& i : g_worst) i.ms = 0;
	static int turn = 0;
	if(++turn % 6) return;
	for(int off = 0; off < 2; off++)
	{
		auto& t = g_totals[off];
		if(!t.samples) continue;
		const char* what = off ? g_hostVariantName : "with the city";
		HostLog("[GAME] %s, %% of %u samples in a function and what it calls:%s", what, t.samples, Largest(t.in, t.samples, 44, 0.015f).c_str());
		HostLog("[GAME] %s, in it alone:%s", what, Largest(t.top, t.samples, 40, 0.004f).c_str());
		if(t.slowSamples > 200) HostLog("[GAME] %s, %% of %u samples of the slow images:%s", what, t.slowSamples, Largest(t.slowIn, t.slowSamples, 44, 0.015f).c_str());
	}
}

void ImagesReset()
{
	for(auto& t : g_totals)
	{
		auto in = std::move(t.in), slowIn = std::move(t.slowIn), top = std::move(t.top);
		t = TOTAL();
		for(auto* v : {&in, &slowIn, &top}) std::fill(v->begin(), v->end(), 0);
		t.in = std::move(in), t.slowIn = std::move(slowIn), t.top = std::move(top);
	}
	for(auto& i : g_worst) i.ms = 0;
	HostLog("[BENCH] counting from here");
}
