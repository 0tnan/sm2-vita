// Runs the game in Play! on the Mac with the Vita's GS handler over the
// software GXM and writes the screen as BMP files.
//   maccheck <iso> <out dir> <pad script> [ombres 0|1]
// Script: one action per line, "key[+key]:ms", "wait:ms", "shot" (ms of
// emulated time, 20 ms per vblank).
#include "../src/settings.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>
#include "../src/stick.h"
#include "../src/GSH_Gxm.h"
#include "AppConfig.h"
#include "PH_Generic.h"
#include "PS2VM.h"
#include "PS2VM_Preferences.h"
#include "PathUtils.h"
#include "Sm2Probe.h"

extern std::mutex g_screenMutex;
extern std::vector<uint32_t> g_screen;
fs::path CAppConfig::GetBasePath() const
{
	auto p = Framework::PathUtils::GetPersonalDataPath() / "Play Data Files";
	Framework::PathUtils::EnsurePathExists(p);
	return p;
}

using C = PS2::CControllerInfo;
static std::atomic<uint32> g_held{0}, g_axes{0x7F7F7F7F};
static std::atomic<int> g_shadows{1};

class CPad : public CPadHandler
{
	void Update(uint8* ram) override
	{
		for(auto* p : m_interfaces)
		{
			for(int b = C::DPAD_UP; b < C::MAX_BUTTONS; b++) p->SetButtonState(0, static_cast<C::BUTTON>(b), g_held >> b & 1, ram);
			// SM2_POKE=<value>:<hex address>,<hex address>... : floats of the game's memory, at every vertical blank
			static const char* poke = getenv("SM2_POKE");
			if(poke)
			{
				char* end;
				const float value = strtof(poke, &end);
				while(*end) { uint32 at = strtoul(end + 1, &end, 16); memcpy(ram + (at & 0x1FFFFFF), &value, 4); }
			}
			// SM2_STICK=1: as on the console, see stick.h (another value: where to look first)
			static const uint32 fine = getenv("SM2_STICK") ? strtoul(getenv("SM2_STICK"), nullptr, 16) : 0;
			uint32 left = g_axes;
			if(fine)
			{
				static FineStick stick;
				static bool first = fine > 1;
				if(first) stick.axes = fine, first = false;
				uint8 xy[2] = {static_cast<uint8>(left), static_cast<uint8>(left >> 8)};
				FineStick::Centre(xy[0], xy[1]);
				left = (left & ~0xFFFFu) | xy[0] | xy[1] << 8;
				uint32 id; memcpy(&id, ram + 0x6086A4, 4);
				const bool had = stick.found;
				if(id == 0x668A98) stick.Apply(ram);
				if(stick.found != had) fprintf(stderr, "[CHECK] the hero's axes: %s, %08X\n", stick.found ? "found" : "lost", stick.axes);
			}
			for(int a = 0; a < 4; a++) p->SetAxisState(0, static_cast<C::BUTTON>(a), left >> (a * 8) & 255, ram);
		}
		uint32 id, options, v = g_shadows ? 0 : 1;
		memcpy(&id, ram + 0x6086A4, 4);
		memcpy(&options, ram + 0x608CC0, 4);
		static bool said = false;
		if(!said && id == 0x668A98 && options) said = true, fprintf(stderr, "[CHECK] options object at %08X, shadows %d\n", options, (int)g_shadows);
		if(id == 0x668A98 && options && options < 0x1FFF000) memcpy(ram + options + 4 + 4 * 83, &v, 4);
	}
};

static void Shot(const std::string& path)
{
	std::lock_guard<std::mutex> lock(g_screenMutex);
	if(g_screen.empty()) { fprintf(stderr, "[CHECK] no image yet\n"); return; }
	uint32_t hdr[14] = {}, size = 960 * 544 * 4;
	uint8_t head[54] = {'B', 'M'};
	(void)hdr;
	auto w32 = [&](int o, uint32_t v) { memcpy(head + o, &v, 4); };
	w32(2, 54 + size), w32(10, 54), w32(14, 40), w32(18, 960), w32(22, static_cast<uint32_t>(-544)), w32(26, 1 | 32 << 16), w32(34, size);
	std::ofstream f(path, std::ios::binary);
	f.write(reinterpret_cast<char*>(head), 54);
	for(uint32_t p : g_screen)
	{
		uint32_t q = (p & 0xFF00FF00) | (p & 255) << 16 | (p >> 16 & 255);
		f.write(reinterpret_cast<char*>(&q), 4);
	}
	fprintf(stderr, "[CHECK] %s\n", path.c_str());
}

extern bool g_hostTrace;
static std::string g_outDir;
#ifdef DRAWLOG
int g_drawLog = 0;
#endif
void HostTraceDump(const char* name, const void* data, unsigned size) { std::ofstream(g_outDir + "/" + name + ".bin", std::ios::binary).write(static_cast<const char*>(data), size); }
// SM2_WAV=file: the sound of the game, as made
#include "sound/SoundHandler.h"
class CWavWriter : public CSoundHandler
{
public:
	CWavWriter() : m_file(getenv("SM2_WAV"), std::ios::binary) { Head(); }
	void Reset() override {}
	bool HasFreeBuffers() override { return true; }
	void RecycleBuffers() override {}
	void Write(int16* samples, unsigned int count, unsigned int) override
	{
		m_file.seekp(0, std::ios::end), m_file.write(reinterpret_cast<char*>(samples), count * 2), m_bytes += count * 2;
		m_file.seekp(0), Head(), m_file.flush();
	}

private:
	void Head()
	{
		uint32 h[11] = {0x46464952, m_bytes + 36, 0x45564157, 0x20746D66, 16, 0x00020001, 44100, 176400, 0x00100004, 0x61746164, m_bytes};
		m_file.write(reinterpret_cast<char*>(h), 44);
	}
	std::ofstream m_file;
	uint32 m_bytes = 0;
};

// for a debugger: what the script "fly" looks at
extern "C" __attribute__((noinline)) void WatchThis(volatile uint32* p) { __asm__ volatile("" : : "r"(p) : "memory"); }

extern "C" void Sm2Vu1Report();
// no settings page here
#include "../src/menu.h"
#include "../src/languages.h"
void Menu::SetPictures(uint32_t* const*) {}
int Menu::Shown(int&) { return -1; }

extern int g_hostSmooth, g_hostSmoothWanted;
int main(int argc, char** argv)
{
	g_hostTrace = getenv("TRACE") != nullptr;
	g_hostSmooth = g_hostSmoothWanted = 0;
	extern int g_hostBlend;
	if(getenv("BLEND")) g_hostBlend = atoi(getenv("BLEND"));
	extern int g_hostStrips, g_hostConversions, g_hostPalettes, g_hostShuffle;
	extern uint32 (*(*g_hostBlockFind)(CMIPS&, uint32, uint32))(CMIPS*, uint32);
	extern uint32 (*IopBlockFind(CMIPS&, uint32, uint32))(CMIPS*, uint32);
	if(!getenv("SM2_IOP") || atoi(getenv("SM2_IOP"))) g_hostBlockFind = IopBlockFind;
	if(getenv("SM2_SHUFFLE")) g_hostShuffle = atoi(getenv("SM2_SHUFFLE"));
	if(getenv("SM2_PALETTES")) g_hostPalettes = atoi(getenv("SM2_PALETTES"));
	if(getenv("SM2_CONVERSIONS")) g_hostConversions = atoi(getenv("SM2_CONVERSIONS"));
	if(getenv("SM2_STRIPS")) g_hostStrips = atoi(getenv("SM2_STRIPS"));
	g_outDir = argv[2];
	if(argc > 4) g_shadows = atoi(argv[4]);
	std::map<std::string, int> keys = {{"up", C::DPAD_UP}, {"down", C::DPAD_DOWN}, {"left", C::DPAD_LEFT}, {"right", C::DPAD_RIGHT}, {"select", C::SELECT}, {"start", C::START},
		{"square", C::SQUARE}, {"triangle", C::TRIANGLE}, {"circle", C::CIRCLE}, {"cross", C::CROSS}, {"l1", C::L1}, {"l2", C::L2}, {"r1", C::R1}, {"r2", C::R2}};
	CAppConfig::GetInstance().RegisterPreferenceInteger(PREF_AUDIO_SPUBLOCKCOUNT, 22);
	auto vm = new CPS2VM();
	CAppConfig::GetInstance().SetPreferencePath(PREF_PS2_CDROM0_PATH, fs::path(argv[1]));
	CAppConfig::GetInstance().SetPreferenceBoolean(PREF_PS2_LIMIT_FRAMERATE, getenv("SM2_LIMIT") != nullptr);
	vm->Initialize();
	vm->CreatePadHandler([]() -> CPadHandler* { return new CPad(); });
	vm->CreateGSHandler(CGSH_Gxm::GetFactoryFunction());
	if(getenv("SM2_WAV")) vm->CreateSoundHandler([]() -> CSoundHandler* { return new CWavWriter(); });
	auto gs = static_cast<CGSH_Gxm*>(vm->GetGSHandler());
	vm->ReloadFrameRateLimit();
	vm->Reset();
	extern uint8* g_hostEeRam;
	g_hostEeRam = vm->m_ee->m_ram;
	vm->m_ee->m_os->BootFromCDROM();
	// SM2_TEXTS, SM2_VOICES: the options textes and voix (0 EN, 2 FR, 3 DE, 4 ES, 5 IT). The English voices: voix.sh makes a disc that has them
	if(getenv("SM2_TEXTS") || getenv("SM2_VOICES")) LanguagesStart(g_hostEeRam, getenv("SM2_TEXTS") ? atoi(getenv("SM2_TEXTS")) : FRENCH, getenv("SM2_VOICES") ? atoi(getenv("SM2_VOICES")) : FRENCH);
	vm->Resume();
	// STATE=file: start from a saved state; "save:name" in a script writes one
	if(getenv("STATE")) fprintf(stderr, "[CHECK] state loaded: %d\n", vm->LoadState(getenv("STATE")).get());
	// SM2_TRACK=file: at each vertical blank, the images so far, the game's own clock and where the hero is
	if(getenv("SM2_TRACK"))
		std::thread([]() {
			FILE* f = fopen(getenv("SM2_TRACK"), "w");
			auto u = [](uint32 a) { return *reinterpret_cast<uint32*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			auto g = [](uint32 a) { return *reinterpret_cast<float*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			for(uint64 last = 0;; std::this_thread::sleep_for(std::chrono::microseconds(200)))
			{
				if(sm2_ctr[SM2_VBLANKS] == last) continue;
				last = sm2_ctr[SM2_VBLANKS];
				uint32 world = u(0x5E2A90), hero = world ? u(u(world + 456) + 48) : 0, game = u(0x608694);
				if(!hero || !game) continue;
				fprintf(f, "%llu %u %.4f %.3f %.3f %.3f %08X %.4f\n", last, g_hostLists, g(game + 124), g(hero + 48), g(hero + 52), g(hero + 56), g_held | (g_axes == 0x7F7F7F7F ? 0 : 0x10000000) | (g_axes & 0xFFFF) << 8, std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count());
				fflush(f);
			}
		}).detach();
	std::ifstream script(argv[3]);
	std::string line, out = argv[2];
	int shots = 0;
	auto t0 = std::chrono::steady_clock::now();
	if(getenv("SM2_EE_CAP")) sm2_ee_cap_arm = 1; // captures of EE functions (PS2VM.cpp), from the state loaded
	if(getenv("SM2_SCENES")) // as on the console: a scene with sound is not left behind the loading screen (scene.cpp)
		std::thread([]() {
			for(uint64 seen = 0;; std::this_thread::sleep_for(std::chrono::microseconds(300)))
				if(g_hostEeRam && sm2_ctr[SM2_VBLANKS] != seen) seen = sm2_ctr[SM2_VBLANKS], SceneApply(g_hostEeRam, true);
		}).detach();
	auto wait = [&](int ms) {
		uint64 end = sm2_ctr[SM2_VBLANKS] + std::max(1, ms / 20);
		while(sm2_ctr[SM2_VBLANKS] < end) std::this_thread::sleep_for(std::chrono::microseconds(500));
	};
	auto twins = [&]() {
		auto& v = vm->m_ee->m_vif1Stats;
		unsigned n = std::max(1u, v.twins.load());
		fprintf(stderr, "[CHECK] %u lists, %u done by two threads, %u with a wrong start; %u us for the first half, %u for the second (scan %u), %u apart; last cut at %u of %u\n",
		        v.chains, v.twins.load(), v.twinsWrong.load(), v.twinFirstUs / n, v.twinSecondUs / n, v.twinScanUs / n, v.twinGapUs / n, v.twinGroup.load(), v.twinGroups.load());
		fprintf(stderr, "[CHECK] list in reserve: %u told early, %u wrong; waits (ms, times): late %u %u, vblank %u %u, register %u %u, other %u %u, memory %u %u; textures freed meanwhile %u, %u still read; from the disc %u, %u\n", v.toldEarly, v.toldWrong,
		        v.waitUs[0] / 1000, v.waits[0], v.waitUs[1] / 1000, v.waits[1], v.waitUs[2] / 1000, v.waits[2], v.waitUs[3] / 1000, v.waits[3], v.waitUs[4] / 1000, v.waits[4], v.toldFrees, v.toldFreesUsed, v.toldWrites, v.toldWritesUsed);
	};
	while(std::getline(script, line))
	{
		if(line.empty()) continue;
		auto colon = line.find(':');
		std::string what = line.substr(0, colon);
		int ms = colon == std::string::npos ? 0 : atoi(line.c_str() + colon + 1);
		if(what == "events") // events:n : the n last events of all threads
		{
			uint32 last = g_hostEventCount;
			for(uint32 i = last - std::min<uint32>(last, ms), t = g_hostEvents[i % HOST_EVENTS].us; i != last; i++)
			{
				const auto& e = g_hostEvents[i % HOST_EVENTS];
				fprintf(stderr, "[EVENT] %8.1f %s %d\n", (e.us - t) / 1e3, e.name, e.value);
			}
			fprintf(stderr, "[EVENT] %u write buffers, waited for %u times; vblanks %llu, time %.3f s\n", gs->m_writeBufferCount.load(), gs->m_writeBufferWaits.load(), sm2_ctr[SM2_VBLANKS], std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
			continue;
		}
		if(what == "pieces") // pieces:n : SM2_PIECES keeps the pieces of n lists
		{
			extern bool g_sm2Pieces;
			uint32 lists = g_hostLists;
			while(g_hostLists == lists) std::this_thread::sleep_for(std::chrono::microseconds(100));
			g_sm2Pieces = true;
			while(g_hostLists - lists < ms + 1) std::this_thread::sleep_for(std::chrono::microseconds(100));
			g_sm2Pieces = false;
			continue;
		}
		if(what == "shot")
		{
			auto s = gs->FetchStats();
			double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
			unsigned n = std::max(1u, s.presents);
			fprintf(stderr, "[CHECK] %.0f s, vblank %llu, %u images: per image %u draws, %u scenes, %u vertices, %u conversions (%u kept); %u textures (%u kept) %u KB, %u waits (%u targets, %u ring), %u KB into targets, %u renames; uploads: %u, %u same, %u known, %u KB stored; strips %u %%, %u copied, %u no room; palettes: %u loads, %u read per image\n", sec,
				(unsigned long long)sm2_ctr[SM2_VBLANKS], s.presents, s.draws / n, s.scenes / n, s.vertices / n, s.conversions / n, s.conversionsKept / n, s.texUploads, s.texturesKept, s.texBytes / 1024, s.waits, s.waitsTarget, s.waitsRing, s.targetBytes / 1024, s.renames, s.uploads, s.uploadsSame, s.uploadsKnown, s.storedBytes / 1024, static_cast<unsigned>(s.stripVertices * 100ull / std::max(1u, s.vertices)), s.stripsCopied, s.areasShort, s.paletteLoads / n, s.paletteReads / n);
			char name[32];
			snprintf(name, sizeof(name), "/s%02d.bmp", shots++);
			Shot(out + name);
			twins();
			continue;
		}
#ifdef DRAWLOG
		if(what == "log" || what == "logall") // logall: the registers and the triangles of the 256 wide targets too
		{
			extern int g_drawLog;
			g_drawLog = what == "logall" ? 2 : 1;
			wait(ms);
			g_drawLog = 0;
			continue;
		}
#endif
		if(what == "fly") // fly:n dx dz : the hero goes that far at each of the next n vertical blanks, above the roofs, and the city has to follow
		{
			float dx = 0, dz = 0, height = 150;
			sscanf(line.c_str() + colon + 1, "%d %f %f %f", &ms, &dx, &dz, &height);
			auto u = [](uint32 a) -> uint32& { return *reinterpret_cast<uint32*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			auto f = [](uint32 a) -> float& { return *reinterpret_cast<float*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			uint32 hero = u(u(u(0x5E2A90) + 456) + 48), part = u(u(u(0x5E3B70)) + 32);
			static float x = 0, z = 0; // the next "fly" goes on from there
			if(!x && !z) x = f(hero + 48), z = f(hero + 56);
			WatchThis(&u(part + 28));
			int busy = 0, longest = 0, loads = 0;
			for(int k = 0; k < ms; k++, wait(20))
			{
				f(hero + 48) = x += dx, f(hero + 52) = height, f(hero + 56) = z += dz;
				int state = u(part + 28);
				static uint32 since = 0, pics = 0, kb = 0; static std::string stages; static int before = 0;
				if(state && !busy) loads++, since = static_cast<uint32>(sm2_ctr[SM2_VBLANKS]), pics = g_hostLists, stages.clear(), before = 0;
				if(state != before && (state || busy)) stages += " " + std::to_string(state) + "@" + std::to_string(static_cast<uint32>(sm2_ctr[SM2_VBLANKS]) - since), before = state;
				if(!state && busy > 60)
				{
					fprintf(stderr, "[LOAD] vblank %u hero %.0f %.0f: %d vblanks, %u images, stages%s :", since, x, z, static_cast<uint32>(sm2_ctr[SM2_VBLANKS]) - since, g_hostLists - pics, stages.c_str());
					for(uint32 q = u(part + 4); q < u(part + 8); q += 4) if(u(u(q) + 32)) fprintf(stderr, " %s(%u)", reinterpret_cast<const char*>(g_hostEeRam + (u(q) & 0x1FFFFFF)), u(u(q) + 32));
					fprintf(stderr, "\n");
				}
				busy = state ? busy + 1 : 0;
				longest = std::max(longest, busy);
				if(k % 100 == 0) fprintf(stderr, "[FLY] vblank %llu hero %.0f %.0f %.0f state %u for %d vblanks, %d loads, longest %d; %.1f s\n", sm2_ctr[SM2_VBLANKS], f(hero + 48), f(hero + 52), f(hero + 56), state, busy, loads, longest,
					std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
			}
			continue;
		}
		if(what == "tour") // tour:n x z dx dz height : n places; at each, once its districts are loaded, the picture with, without and with what SM2_VU1_DROP drops
		{
			extern std::atomic<int> g_sm2Drop;
			float x = 0, z = 0, dx = 0, dz = 0, height = 150;
			sscanf(line.c_str() + colon + 1, "%d %f %f %f %f %f", &ms, &x, &z, &dx, &dz, &height);
			auto u = [](uint32 a) -> uint32& { return *reinterpret_cast<uint32*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			auto f = [](uint32 a) -> float& { return *reinterpret_cast<float*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			g_sm2Drop = 0;
			for(int k = 0; k < ms; k++, x += dx, z += dz)
			{
				uint32 hero = u(u(u(0x5E2A90) + 456) + 48), part = u(u(u(0x5E3B70)) + 32);
				uint64 from = sm2_ctr[SM2_VBLANKS], idle = from;
				auto hold = [&]() { f(hero + 48) = x, f(hero + 52) = height, f(hero + 56) = z; std::this_thread::sleep_for(std::chrono::milliseconds(2)); };
				while(sm2_ctr[SM2_VBLANKS] - idle < 60 && sm2_ctr[SM2_VBLANKS] - from < 600)
				{
					hold();
					if(u(part + 28)) idle = sm2_ctr[SM2_VBLANKS];
				}
				if(getenv("SM2_VU1_MARK"))
				{
					uint32 lists = g_hostLists;
					while(g_hostLists - lists < 4) hold();
					unsigned seen = 0;
					{
						std::lock_guard<std::mutex> lock(g_screenMutex);
						for(uint32 c : g_screen) if((c >> 8 & 255) + 24 < std::min(c & 255, c >> 16 & 255)) seen++;
					}
					fprintf(stderr, "[TOUR] %d: %.0f %.0f %.0f, state %u, %u pixels seen = %.2f %%\n", k, x, height, z, u(part + 28), seen, seen * 100.0 / (960 * 544));
					char name[48];
					snprintf(name, sizeof(name), "/s%02d.bmp", shots++), Shot(out + name);
					continue;
				}
				std::vector<uint32> pictures[3];
				for(int i = 0; i < 3; i++)
				{
					g_sm2Drop = i == 1;
					uint32 lists = g_hostLists;
					while(g_hostLists - lists < 4) hold();
					std::lock_guard<std::mutex> lock(g_screenMutex);
					pictures[i] = g_screen;
				}
				g_sm2Drop = 0;
				auto differ = [&](int a, int b) {
					unsigned n = 0;
					for(size_t i = 0; i < pictures[a].size(); i++)
						for(int c = 0; c < 24; c += 8)
							if(std::abs(static_cast<int>(pictures[a][i] >> c & 255) - static_cast<int>(pictures[b][i] >> c & 255)) > 12) { n++; break; }
					return n;
				};
				unsigned change = differ(0, 1), noise = differ(0, 2);
				// what neither picture with it explains
				unsigned sure = 0;
				for(size_t i = 0; i < pictures[0].size(); i++)
				{
					auto far = [&](uint32 a, uint32 b) { for(int c = 0; c < 24; c += 8) if(std::abs(static_cast<int>(a >> c & 255) - static_cast<int>(b >> c & 255)) > 12) return true; return false; };
					if(far(pictures[0][i], pictures[1][i]) && far(pictures[2][i], pictures[1][i]) && !far(pictures[0][i], pictures[2][i])) sure++;
				}
				fprintf(stderr, "[TOUR] %d: %.0f %.0f %.0f, state %u, %u changed, %u alone, %u for sure\n", k, x, height, z, u(part + 28), change, noise, sure);
				if(sure > 1500 && shots < 95)
					for(int i = 0; i < 2; i++)
					{
						char name[48];
						snprintf(name, sizeof(name), "/s%02d-%03d%c.bmp", shots, k, i ? 'b' : 'a');
						std::lock_guard<std::mutex> lock(g_screenMutex);
						auto keep = g_screen;
						g_screen = pictures[i];
						g_screenMutex.unlock(), Shot(out + name), g_screenMutex.lock();
						g_screen = keep;
						shots++;
					}
			}
			continue;
		}
		if(what == "rate") // rate:ms : speed and images per second during that time
		{
			uint64 v = sm2_ctr[SM2_VBLANKS]; uint32 l = g_hostLists;
			auto from = std::chrono::steady_clock::now();
			std::this_thread::sleep_for(std::chrono::milliseconds(ms));
			double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
			fprintf(stderr, "[RATE] %.1f vblank/s, %.2f images/s\n", (sm2_ctr[SM2_VBLANKS] - v) / t, (g_hostLists - l) / t);
			continue;
		}
		if(what == "city") // city:n : n times every 200 ms, where the hero and the camera are and which districts are loaded
		{
			auto u = [](uint32 a) { return *reinterpret_cast<uint32*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			auto f = [](uint32 a) { return *reinterpret_cast<float*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			for(int k = 0; k < ms; k++, wait(200))
			{
				uint32 hero = u(u(u(0x5E2A90) + 456) + 48), part = u(u(u(0x5E3B70)) + 32);
				fprintf(stderr, "[CITY] vblank %llu hero %.1f %.1f %.1f state %u:", sm2_ctr[SM2_VBLANKS], f(hero + 48), f(hero + 52), f(hero + 56), u(part + 28));
				for(uint32 a = u(part + 4); a < u(part + 8); a += 4)
					if(u(u(a) + 32)) fprintf(stderr, " %s(%u)", reinterpret_cast<const char*>(g_hostEeRam + (u(a) & 0x1FFFFFF)), u(u(a) + 32));
				fprintf(stderr, "\n");
			}
			continue;
		}
		if(what == "move") // move:x,y,z : puts the hero there
		{
			auto u = [](uint32 a) { return *reinterpret_cast<uint32*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			float v[3] = {};
			sscanf(line.c_str() + colon + 1, "%f,%f,%f", &v[0], &v[1], &v[2]);
			memcpy(g_hostEeRam + ((u(u(u(0x5E2A90) + 456) + 48) + 48) & 0x1FFFFFF), v, 12);
			continue;
		}
		if(what == "zone") // zone:name : the active particle effects of that name are put in the game's queue of the things whose zone has to be found again
		{
			vm->Pause();
			auto u = [](uint32 a) -> uint32& { return *reinterpret_cast<uint32*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			const std::string name = line.substr(colon + 1);
			for(uint32 e = u(0x5E5E50), n = 0; e && n < 200; e = u(e + 188), n++)
			{
				if(name != reinterpret_cast<const char*>(g_hostEeRam + ((e + 16) & 0x1FFFFFF))) continue;
				uint32& count = u(0x5E5300);
				fprintf(stderr, "[ZONE] %s %X: zone %X before, queue %u\n", name.c_str(), e, u(e + 112), count);
				if(u(e + 8) & 0x800000 || count >= 600) continue;
				u(0x5E48F8 + 4 * count++) = u(e + 56), u(e + 8) |= 0x800040;
			}
			vm->Resume();
			continue;
		}
		if(what == "poke") // poke:address=value (hexadecimal) in the EE's memory
		{
			*reinterpret_cast<uint32*>(g_hostEeRam + (strtoul(line.c_str() + colon + 1, nullptr, 16) & 0x1FFFFFF)) = strtoul(line.c_str() + line.find('=') + 1, nullptr, 16);
			continue;
		}
		if(what == "set" || what == "get") // set:name=value, get:name : a variable of the game's script (tables at 6075B8 and 6075BC)
		{
			auto u = [](uint32 a) { return *reinterpret_cast<uint32*>(g_hostEeRam + (a & 0x1FFFFFF)); };
			std::string name = line.substr(colon + 1);
			auto eq = name.find('=');
			float v = eq == std::string::npos ? 0 : atof(name.c_str() + eq + 1);
			name = name.substr(0, eq);
			for(uint32 table : {0x6075B8, 0x6075BC})
				for(uint32 i = 0, t = u(table), n = u(t + 16), d = u(t + 12); i < n; i++)
				{
					if(name != reinterpret_cast<const char*>(g_hostEeRam + (u(d + 8 * i) & 0x1FFFFFF))) continue;
					auto f = reinterpret_cast<float*>(g_hostEeRam + (u(d + 8 * i + 4) & 0x1FFFFFF));
					fprintf(stderr, "[CHECK] %s = %g", name.c_str(), *f);
					if(what == "set") *f = v, fprintf(stderr, " -> %g", v);
					fprintf(stderr, "\n");
				}
			continue;
		}
		if(what == "save")
		{
			fprintf(stderr, "[CHECK] state saved: %d\n", vm->SaveState(out + "/" + line.substr(colon + 1)).get());
			continue;
		}
		if(what != "wait")
		{
			std::stringstream ss(what);
			std::string k;
			uint32 held = 0, axes = 0x7F7F7F7F;
			while(std::getline(ss, k, '+'))
			{
				if(k == "lup") axes = (axes & ~0xFF00u);
				else if(k == "ldown") axes |= 0xFF00;
				else if(k == "lleft") axes &= ~0xFFu;
				else if(k == "lright") axes |= 0xFF;
				else if(k.compare(0, 3, "lx=") == 0) axes = (axes & ~0xFFu) | (std::stoul(k.substr(3)) & 0xFF); // 127: at rest
				else if(k.compare(0, 3, "ly=") == 0) axes = (axes & ~0xFF00u) | (std::stoul(k.substr(3)) & 0xFF) << 8;
				else if(keys.count(k)) held |= 1u << keys[k];
			}
			g_held = held, g_axes = axes;
		}
		wait(ms);
		if(ms % 10 == 1) continue; // 1501: straight to the next line, without letting go
		g_held = 0, g_axes = 0x7F7F7F7F;
		if(what != "wait") wait(200);
	}
	twins();
#ifdef CULLSTAT
	extern void (*g_cullReport)();
	if(g_cullReport) g_cullReport();
#endif
	Sm2Vu1Report();
	fprintf(stderr, "[CHECK] end\n");
#ifdef SM2_CHECK_UNPACK
	exit(0); // the counts are printed then
#endif
	_Exit(0);
}
