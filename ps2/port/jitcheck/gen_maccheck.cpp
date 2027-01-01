// Runs the game in Play! on the Mac with the Vita's GS handler over the
// software GXM and writes the screen as BMP files.
//   maccheck <iso> <out dir> <pad script> [ombres 0|1]
// Script: one action per line, "key[+key]:ms", "wait:ms", "shot" (ms of
// emulated time, 20 ms per vblank).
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
			for(int a = 0; a < 4; a++) p->SetAxisState(0, static_cast<C::BUTTON>(a), g_axes >> (a * 8) & 255, ram);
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

extern "C" void JitCheckReport();
int main(int argc, char** argv)
{
	if(argc > 4) g_shadows = atoi(argv[4]);
	std::map<std::string, int> keys = {{"up", C::DPAD_UP}, {"down", C::DPAD_DOWN}, {"left", C::DPAD_LEFT}, {"right", C::DPAD_RIGHT}, {"select", C::SELECT}, {"start", C::START},
		{"square", C::SQUARE}, {"triangle", C::TRIANGLE}, {"circle", C::CIRCLE}, {"cross", C::CROSS}, {"l1", C::L1}, {"l2", C::L2}, {"r1", C::R1}, {"r2", C::R2}};
	CAppConfig::GetInstance().RegisterPreferenceInteger(PREF_AUDIO_SPUBLOCKCOUNT, 22);
	auto vm = new CPS2VM();
	CAppConfig::GetInstance().SetPreferencePath(PREF_PS2_CDROM0_PATH, fs::path(argv[1]));
	CAppConfig::GetInstance().SetPreferenceBoolean(PREF_PS2_LIMIT_FRAMERATE, false);
	vm->Initialize();
	vm->CreatePadHandler([]() -> CPadHandler* { return new CPad(); });
	vm->CreateGSHandler(CGSH_Gxm::GetFactoryFunction());
	auto gs = static_cast<CGSH_Gxm*>(vm->GetGSHandler());
	vm->ReloadFrameRateLimit();
	vm->Reset();
	vm->m_ee->m_os->BootFromCDROM();
	vm->Resume();
	// STATE=file: start from a saved state; "save:name" in a script writes one
	if(getenv("STATE")) fprintf(stderr, "[CHECK] state loaded: %d\n", vm->LoadState(getenv("STATE")).get());
	std::ifstream script(argv[3]);
	std::string line, out = argv[2];
	int shots = 0;
	auto t0 = std::chrono::steady_clock::now();
	auto wait = [&](int ms) {
		uint64 end = sm2_ctr[SM2_VBLANKS] + std::max(1, ms / 20);
		while(sm2_ctr[SM2_VBLANKS] < end) std::this_thread::sleep_for(std::chrono::microseconds(500));
	};
	while(std::getline(script, line))
	{
		if(line.empty()) continue;
		auto colon = line.find(':');
		std::string what = line.substr(0, colon);
		int ms = colon == std::string::npos ? 0 : atoi(line.c_str() + colon + 1);
		if(what == "shot")
		{
			auto s = gs->FetchStats();
			double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
			unsigned n = std::max(1u, s.presents);
			fprintf(stderr, "[CHECK] %.0f s, vblank %llu, %u images: per image %u draws, %u scenes, %u vertices, %u conversions; %u textures %u KB, %u waits (%u targets, %u ring), %u KB into targets, %u renames\n", sec,
				(unsigned long long)sm2_ctr[SM2_VBLANKS], s.presents, s.draws / n, s.scenes / n, s.vertices / n, s.conversions / n, s.texUploads, s.texBytes / 1024, s.waits, s.waitsTarget, s.waitsRing, s.targetBytes / 1024, s.renames);
			char name[32];
			snprintf(name, sizeof(name), "/s%02d.bmp", shots++);
			Shot(out + name);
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
				else if(keys.count(k)) held |= 1u << keys[k];
			}
			g_held = held, g_axes = axes;
		}
		wait(ms);
		g_held = 0, g_axes = 0x7F7F7F7F;
		if(what != "wait") wait(200);
	}
	JitCheckReport(); fprintf(stderr, "[CHECK] end\n");
	_Exit(0);
}
