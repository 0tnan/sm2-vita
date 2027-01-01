#include "bench.h"
#include <psp2/ctrl.h>
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "Sm2Probe.h"
#include <atomic>

void HostLog(const char*, ...);
#define ROOT "ux0:data/sm2vita"
BENCH g_bench;
std::string g_dataDir = ROOT;
struct PACE { uint32_t what, us, value; };
static std::vector<PACE> g_pace;
static std::atomic<uint32_t> g_paceCount{0};

void BenchLoad()
{
	FILE* f = fopen(ROOT "/banc/go.txt", "r");
	if(!f) return;
	char line[256];
	while(fgets(line, sizeof(line), f))
	{
		int v;
		unsigned at, buttons, a[4];
		if(sscanf(line, "secondes=%d", &v) == 1) g_bench.seconds = v;
		if(sscanf(line, "avant=%d", &v) == 1) g_bench.skip = v;
		if(sscanf(line, "profil=%d", &v) == 1) g_bench.profile = v;
		if(sscanf(line, "vblanks=%u %u", &at, &buttons) == 2) g_bench.first = at, g_bench.last = buttons;
		if(sscanf(line, "photo=%d", &v) == 1) g_bench.photos.push_back(v);
		if(sscanf(line, "image=%d", &v) == 1) g_bench.images.push_back(v);
		if(sscanf(line, "cote=%d", &v) == 1) g_bench.side = v;
		if(float x, z; sscanf(line, "but=%f %f", &x, &z) == 2) g_bench.tour.push_back({x, z});
		if(sscanf(line, "pad=%u %x %u %u %u %u", &at, &buttons, a, a + 1, a + 2, a + 3) == 6)
			g_bench.pad.push_back({at, buttons, {static_cast<uint8_t>(a[0]), static_cast<uint8_t>(a[1]), static_cast<uint8_t>(a[2]), static_cast<uint8_t>(a[3])}});
	}
	fclose(f);
	sceIoRemove(ROOT "/banc/go.txt");
	std::sort(g_bench.pad.begin(), g_bench.pad.end(), [](const BENCH::PAD& a, const BENCH::PAD& b) { return a.at < b.at; });
	g_bench.on = true;
	g_pace.resize(90000);
	g_dataDir = ROOT "/banc";
}

const BENCH::PAD* BenchPad(uint32_t vblanks)
{
	static const BENCH::PAD none = {0, 0, {0x80, 0x80, 0x80, 0x80}};
	const BENCH::PAD* p = &none;
	if(g_bench.running)
		for(auto& q : g_bench.pad)
			if(q.at <= vblanks - g_bench.from) p = &q;
	return p;
}

// A way through the city ("but=x z", one line for each place, round and round), from where the hero and the camera are.
// Buttons pressed blindly for 42 minutes ended up on the shore, jumping into the water: no car and nobody around for half
// of the time, so nothing was said about the streets (2026-12-27, seen by the player).
const BENCH::PAD* BenchTour(const uint8_t* ram, uint32_t vblanks)
{
	static BENCH::PAD pad;
	static struct { uint32_t place = 0, reached = 0, checked = 0, aside = 0, tries = 0, leg = 0, wet = 0; float x = 0, z = 0; } s;
	auto u = [&](uint32_t at) { uint32_t v; memcpy(&v, ram + (at & 0x1FFFFFC), 4); return v; };
	auto f = [&](uint32_t at) { float v; memcpy(&v, ram + (at & 0x1FFFFFC), 4); return v; };
	pad = {0, 0, {0x80, 0x80, 0x80, 0x80}};
	if(!g_bench.running) return &pad;
	const uint32_t world = u(0x5E2A90), hero = u(u(world + 456) + 48), camera = u(u(world + 472) + 12), now = vblanks - g_bench.from;
	const float x = f(hero + 48), y = f(hero + 52), z = f(hero + 56);
	const auto& to = g_bench.tour[s.place % g_bench.tour.size()];
	float dx = to.x - x, dz = to.z - z;
	const float far = sqrtf(dx * dx + dz * dz);
	if(far < 45) s.place++, s.reached++, s.leg = now;
	else if(now - s.leg > 50 * 60) s.place++, s.leg = now; // out of reach: the next one
	s.wet += y < 0;
	if(now - s.checked >= 200)
	{
		// four seconds in the same place: to one side for a while, then to the other
		const float mx = x - s.x, mz = z - s.z;
		if(mx * mx + mz * mz < 36) s.tries++, s.aside = now + 100 + s.tries % 4 * 60;
		s.checked = now, s.x = x, s.z = z;
	}
	if(now % 250 == 0) HostLog("[TOUR] hero %.0f %.0f %.0f, %.0f m to place %u, %u reached, stopped %u times, %u s in the water", x, y, z, far, static_cast<unsigned>(s.place % g_bench.tour.size()), static_cast<unsigned>(s.reached), static_cast<unsigned>(s.tries), static_cast<unsigned>(s.wet / 50));
	// the camera's rows: side, up, forward
	float fx = f(camera + 32), fz = f(camera + 40), rx = f(camera), rz = f(camera + 8);
	const float fl = sqrtf(fx * fx + fz * fz), rl = sqrtf(rx * rx + rz * rz);
	if(!(far > 0.1f && fl > 0.01f && rl > 0.01f)) return &pad;
	if(now < s.aside)
	{
		const float t = s.tries & 1 ? dx : -dx;
		dx = s.tries & 1 ? -dz : dz, dz = t;
	}
	const float ahead = (dx * fx + dz * fz) / (far * fl), side = (dx * rx + dz * rz) / (far * rl) * g_bench.side;
	pad.axes[0] = static_cast<uint8_t>(128 + 120 * side), pad.axes[1] = static_cast<uint8_t>(128 - 120 * ahead);
	// one leg in three on foot, in the street; the others jumping and swinging
	const uint32_t beat = now % 170;
	if(s.place % 3 != 2 || now < s.aside) pad.buttons = beat < 40 ? SCE_CTRL_CROSS : beat >= 50 && beat < 150 ? SCE_CTRL_RTRIGGER : 0;
	return &pad;
}

const int* g_benchThreads = nullptr;
int g_benchWatch = 0;

void BenchVBlank(uint32_t vblanks)
{
	const uint32_t n = vblanks - g_bench.from;
	if(!g_bench.running || !g_bench.last || g_bench.marked > 1 || n < (g_bench.marked ? g_bench.last : g_bench.first)) return;
	auto& m = g_bench.mark[g_bench.marked];
	extern uint32_t g_hostListsUsed;
	if(!g_bench.marked) g_hostListsUsed = 0;
	m.us = sceKernelGetProcessTimeWide(), m.busy = sm2_ctr[SM2_EE_BUSY], m.flips = sm2_ctr[SM2_DISPFB];
	for(int i = 0; i < 7; i++)
	{
		SceKernelThreadInfo info = {};
		info.size = sizeof(info);
		const int thread = i == 6 ? g_benchWatch : g_benchThreads ? g_benchThreads[i] : 0;
		if(thread > 0 && sceKernelGetThreadInfo(thread, &info) >= 0) m.run[i] = info.runClocks;
	}
	g_bench.marked = g_bench.marked + 1;
}

extern std::vector<uint32_t> g_hostListData; // Ee_SubSystem.cpp, option listes=1
extern uint32_t g_hostListsUsed;
void BenchReport()
{
	if(g_hostListsUsed)
	{
		SceUID fd = sceIoOpen((g_dataDir + "/listes.bin").c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
		if(fd >= 0) sceIoWrite(fd, g_hostListData.data(), g_hostListsUsed * 4), sceIoClose(fd);
	}
	const auto &a = g_bench.mark[0], &b = g_bench.mark[1];
	const double images = std::max<uint64_t>(2, b.flips - a.flips) / 2.0;
	auto ms = [&](int i) { return (b.run[i] - a.run[i]) / 1000.0 / images; };
	HostLog("[FIXED] vblanks %u to %u: %u images, %llu M cycles of the EE (check %08llX) in %.2f s: %.2f ms for an image | time of the threads, ms for an image: emu %.2f vif1 %.2f vif2 %.2f gs %.2f spu %.2f iop %.2f watch %.2f",
	        static_cast<unsigned>(g_bench.first), static_cast<unsigned>(g_bench.last), static_cast<unsigned>((b.flips - a.flips) / 2), static_cast<unsigned long long>((b.busy - a.busy) / 1000000), static_cast<unsigned long long>(b.busy - a.busy),
	        (b.us - a.us) / 1e6, (b.us - a.us) / 1000.0 / images, ms(0), ms(1), ms(3), ms(2), ms(4), ms(5), ms(6));
}

void BenchPace(uint32_t what, uint32_t value)
{
	if(!g_bench.running || g_pace.empty()) return;
	const uint32_t n = g_paceCount++;
	if(n < g_pace.size()) g_pace[n] = {what, sceKernelGetProcessTimeLow(), value};
}
void BenchPaceSave()
{
	SceUID fd = sceIoOpen((g_dataDir + "/pas.bin").c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	if(fd >= 0) sceIoWrite(fd, g_pace.data(), std::min<size_t>(g_paceCount, g_pace.size()) * sizeof(PACE)), sceIoClose(fd);
}

void BenchShown(const void* pixels)
{
	BenchPace(PACE_SEEN, reinterpret_cast<uintptr_t>(pixels));
	if(!g_bench.running || std::find(g_bench.images.begin(), g_bench.images.end(), ++g_bench.shown) == g_bench.images.end()) return;
	std::vector<uint32_t> copy(960 * 544);
	memcpy(copy.data(), pixels, copy.size() * 4);
	SceUID fd = sceIoOpen((g_dataDir + "/photo-i" + std::to_string(g_bench.shown) + ".raw").c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	if(fd >= 0) sceIoWrite(fd, copy.data(), copy.size() * 4), sceIoClose(fd);
}

void BenchPhoto(int second)
{
	SceDisplayFrameBuf fb = {};
	fb.size = sizeof(fb);
	if(sceDisplayGetFrameBuf(&fb, SCE_DISPLAY_SETBUF_IMMEDIATE) < 0 || !fb.base) return;
	std::vector<uint32_t> copy(fb.width * fb.height);
	for(unsigned y = 0; y < fb.height; y++) memcpy(&copy[y * fb.width], static_cast<uint32_t*>(fb.base) + y * fb.pitch, fb.width * 4);
	const std::string path = g_dataDir + "/photo-" + std::to_string(second) + ".raw";
	SceUID fd = sceIoOpen(path.c_str(), SCE_O_WRONLY | SCE_O_CREAT | SCE_O_TRUNC, 0666);
	if(fd < 0) return;
	sceIoWrite(fd, copy.data(), copy.size() * 4);
	sceIoClose(fd);
	HostLog("[BENCH] photo at %d s, %ux%u", second, fb.width, fb.height);
}
