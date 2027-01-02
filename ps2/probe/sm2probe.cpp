// sm2probe: a headless libretro frontend for the Play! core, built to measure
// how much work Spider-Man 2 (PS2) asks of the EE, the VUs and the GS.
//
//   sm2probe <core.dylib> <disc.iso> <out_dir> [seconds]
//
// - OpenGL 4.1 core context through CGL, no window: the core renders into an
//   offscreen framebuffer object.
// - Pad from a file (<out_dir>/pad.txt): every new line is one action,
//   "start", "cross:400", "lup+r1:20000" (buttons joined by '+', optional
//   hold time in ms, default 150). Lines run one after the other; "wait:N"
//   holds nothing, "shot" captures the next frame, "bb" dumps the EE block
//   execution counts to <out_dir>/bb.<ms>.bin (also: touch <out_dir>/bb).
// - Every SM2_SHOT_MS (default 3000) the frame is written to
//   <out_dir>/fb/f<ms>.bmp; touching <out_dir>/shot writes one right away.
//   SM2_SHOT_FRAMES=N instead writes fb/n<frame>.bmp every N retro_run calls
//   (same emulated moments from run to run), SM2_FRAMES=M stops after M.
// - Every second a line "[PROBE] t=<ms> ..." prints the cumulative counters
//   the patched core exports (sm2_ctr, see Source/Sm2Probe.h).
#include <OpenGL/OpenGL.h>
#include <OpenGL/gl3.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <unistd.h>

#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "libretro.h"

static std::string g_outDir;
static std::string g_sysDir;
static retro_hw_render_callback g_hw;
static GLuint g_fbo, g_fboTex, g_fboDepth;
static unsigned g_fbW = 640, g_fbH = 512;
static bool g_haveFrame;
static uint64_t g_videoFrames;
static void* g_glLib;

using Clock = std::chrono::steady_clock;
static Clock::time_point g_t0;
// SM2_VCLOCK=1: time is 20 ms per retro_run (PAL frame), so pad actions,
// reports and the end land on the same frames from run to run
static bool g_vclock = getenv("SM2_VCLOCK") != nullptr;
static uint64_t g_vframes;
static uint64_t NowMs()
{
	if(g_vclock) return g_vframes * 20;
	return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g_t0).count();
}

// ---- pad ------------------------------------------------------------------
static int16_t g_buttons[16];
static int16_t g_axis[2][2]; // [left/right][x/y]

struct PadAction
{
	std::vector<std::string> keys;
	uint64_t holdMs;
};
static std::vector<PadAction> g_queue;
static size_t g_queueHead;
static size_t g_padLinesRead;
// core options: pad action "opt=<key>=<value>" (or SM2_OPT_<key>=<value> at
// start); the core sees them through GET_VARIABLE / GET_VARIABLE_UPDATE
static std::map<std::string, std::string> g_opts;
static bool g_optsChanged;
static uint64_t g_actionEnd; // 0: idle
static uint64_t g_gapEnd;
static bool g_shotRequested; // pad action "shot": capture the next frame
static bool g_bbRequested;   // pad action "bb": dump EE block counts
static bool g_eecapRequested; // pad action "eecap": arm EE function captures (SM2_EE_CAP)
static bool g_saveRequested; // pad action "save": write a savestate
static bool g_loadRequested; // pad action "load": restore it
static bool g_vucapRequested; // pad action "vucap": arm VU1 captures (SM2_VU1_CAP)
static bool g_fbdumpRequested; // pad action "fbdump": read back targets SM2_FBDUMP=400,404
static bool g_gsseqRequested; // pad action "gsseq": record the GS draw sequence (sm2_gs_seq), written to gsseq.<ms>.txt

static const std::map<std::string, int> kButtons = {
    {"cross", RETRO_DEVICE_ID_JOYPAD_B}, {"square", RETRO_DEVICE_ID_JOYPAD_Y},
    {"select", RETRO_DEVICE_ID_JOYPAD_SELECT}, {"start", RETRO_DEVICE_ID_JOYPAD_START},
    {"up", RETRO_DEVICE_ID_JOYPAD_UP}, {"down", RETRO_DEVICE_ID_JOYPAD_DOWN},
    {"left", RETRO_DEVICE_ID_JOYPAD_LEFT}, {"right", RETRO_DEVICE_ID_JOYPAD_RIGHT},
    {"circle", RETRO_DEVICE_ID_JOYPAD_A}, {"triangle", RETRO_DEVICE_ID_JOYPAD_X},
    {"l1", RETRO_DEVICE_ID_JOYPAD_L}, {"r1", RETRO_DEVICE_ID_JOYPAD_R},
    {"l2", RETRO_DEVICE_ID_JOYPAD_L2}, {"r2", RETRO_DEVICE_ID_JOYPAD_R2},
    {"l3", RETRO_DEVICE_ID_JOYPAD_L3}, {"r3", RETRO_DEVICE_ID_JOYPAD_R3},
};

static void ApplyKeys(const std::vector<std::string>& keys, bool down)
{
	for(const auto& k : keys)
	{
		auto it = kButtons.find(k);
		if(it != kButtons.end())
		{
			g_buttons[it->second] = down;
			continue;
		}
		int16_t v = down ? 32767 : 0;
		if(k == "lup") g_axis[0][1] = -v;
		else if(k == "ldown") g_axis[0][1] = v;
		else if(k == "lleft") g_axis[0][0] = -v;
		else if(k == "lright") g_axis[0][0] = v;
		else if(k == "rup") g_axis[1][1] = -v;
		else if(k == "rdown") g_axis[1][1] = v;
		else if(k == "rleft") g_axis[1][0] = -v;
		else if(k == "rright") g_axis[1][0] = v;
		else if(k == "shot") { if(down) g_shotRequested = true; }
		else if(k == "bb") { if(down) g_bbRequested = true; }
		else if(k == "save") { if(down) g_saveRequested = true; }
		else if(k == "load") { if(down) g_loadRequested = true; }
		else if(k == "vucap") { if(down) g_vucapRequested = true; }
		else if(k == "eecap") { if(down) g_eecapRequested = true; }
		else if(k == "fbdump") { if(down) g_fbdumpRequested = true; }
		else if(k == "gsseq") { if(down) g_gsseqRequested = true; }
		else if(k.compare(0, 4, "opt=") == 0)
		{
			size_t eq = k.find('=', 4);
			if(down && eq != std::string::npos)
			{
				g_opts[k.substr(4, eq - 4)] = k.substr(eq + 1);
				g_optsChanged = true;
				fprintf(stderr, "[OPT] %s = %s\n", k.substr(4, eq - 4).c_str(), k.substr(eq + 1).c_str());
			}
		}
		else if(k != "wait") fprintf(stderr, "[PAD] unknown key '%s'\n", k.c_str());
	}
}

static void PollPadFile()
{
	// SM2_PAD=<file>: actions from a fixed script instead of <out_dir>/pad.txt
	std::ifstream in(getenv("SM2_PAD") ? std::string(getenv("SM2_PAD")) : g_outDir + "/pad.txt");
	std::string line;
	size_t n = 0;
	while(std::getline(in, line))
	{
		if(n++ < g_padLinesRead) continue;
		g_padLinesRead = n;
		while(!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
		if(line.empty() || line[0] == '#') continue;
		PadAction a{{}, 150};
		auto colon = line.find(':');
		std::string keys = line.substr(0, colon);
		if(colon != std::string::npos) a.holdMs = strtoull(line.c_str() + colon + 1, nullptr, 10);
		size_t p = 0;
		while(p <= keys.size())
		{
			size_t q = keys.find('+', p);
			if(q == std::string::npos) q = keys.size();
			a.keys.push_back(keys.substr(p, q - p));
			p = q + 1;
		}
		g_queue.push_back(a);
	}
}

static void StepPad()
{
	uint64_t now = NowMs();
	if(g_actionEnd)
	{
		if(now < g_actionEnd) return;
		ApplyKeys(g_queue[g_queueHead].keys, false);
		fprintf(stderr, "[PAD] t=%llu release\n", (unsigned long long)now);
		g_queueHead++;
		g_actionEnd = 0;
		g_gapEnd = now + 100;
	}
	if(now < g_gapEnd || g_queueHead >= g_queue.size()) return;
	const auto& a = g_queue[g_queueHead];
	ApplyKeys(a.keys, true);
	g_actionEnd = now + a.holdMs;
	std::string joined;
	for(const auto& k : a.keys) joined += (joined.empty() ? "" : "+") + k;
	fprintf(stderr, "[PAD] t=%llu press %s for %llu ms\n", (unsigned long long)now, joined.c_str(), (unsigned long long)a.holdMs);
}

// ---- libretro callbacks ----------------------------------------------------
static void LogCb(enum retro_log_level level, const char* fmt, ...)
{
	if(level < RETRO_LOG_WARN && !getenv("SM2_VERBOSE")) return;
	va_list ap;
	va_start(ap, fmt);
	fprintf(stderr, "[CORE] ");
	vfprintf(stderr, fmt, ap);
	va_end(ap);
}

static uintptr_t GetFramebuffer() { return g_fbo; }

static retro_proc_address_t GetProcAddress(const char* sym)
{
	return reinterpret_cast<retro_proc_address_t>(dlsym(g_glLib, sym));
}

static bool EnvCb(unsigned cmd, void* data)
{
	switch(cmd)
	{
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*static_cast<const char**>(data) = g_sysDir.c_str();
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
		return *static_cast<retro_pixel_format*>(data) == RETRO_PIXEL_FORMAT_XRGB8888;
	case RETRO_ENVIRONMENT_SET_HW_RENDER:
	{
		auto* hw = static_cast<retro_hw_render_callback*>(data);
		hw->get_current_framebuffer = GetFramebuffer;
		hw->get_proc_address = GetProcAddress;
		g_hw = *hw;
		return true;
	}
	case RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT:
	case RETRO_ENVIRONMENT_SET_VARIABLES:
	case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
	case RETRO_ENVIRONMENT_SET_CONTROLLER_INFO:
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*static_cast<bool*>(data) = g_optsChanged;
		g_optsChanged = false;
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE:
	{
		auto* var = static_cast<retro_variable*>(data);
		auto it = g_opts.find(var->key);
		if(it == g_opts.end())
		{
			std::string env = std::string("SM2_OPT_") + var->key;
			if(const char* v = getenv(env.c_str())) it = g_opts.emplace(var->key, v).first;
		}
		if(it == g_opts.end()) return false;
		var->value = it->second.c_str();
		return true;
	}
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		static_cast<retro_log_callback*>(data)->log = LogCb;
		return true;
	default:
		return false;
	}
}

static void VideoCb(const void* data, unsigned w, unsigned h, size_t)
{
	if(data == RETRO_HW_FRAME_BUFFER_VALID)
	{
		g_fbW = w;
		g_fbH = h;
		g_haveFrame = true;
		g_videoFrames++;
	}
}

static uint64_t g_inputQueries, g_inputHits;
static void InputPollCb() {}

static int16_t InputStateCb(unsigned port, unsigned device, unsigned index, unsigned id)
{
	if(port != 0) return 0;
	g_inputQueries++;
	if(device == RETRO_DEVICE_JOYPAD && id < 16)
	{
		if(g_buttons[id]) g_inputHits++;
		return g_buttons[id];
	}
	if(device == RETRO_DEVICE_ANALOG && index < 2 && id < 2) return g_axis[index][id];
	return 0;
}

static size_t AudioBatchCb(const int16_t*, size_t frames) { return frames; }
static void AudioCb(int16_t, int16_t) {}

// ---- GL ------------------------------------------------------------------
static bool CreateContext()
{
	CGLPixelFormatAttribute attrs[] = {
	    kCGLPFAOpenGLProfile, (CGLPixelFormatAttribute)kCGLOGLPVersion_GL4_Core,
	    kCGLPFAColorSize, (CGLPixelFormatAttribute)24,
	    kCGLPFAAlphaSize, (CGLPixelFormatAttribute)8,
	    kCGLPFADepthSize, (CGLPixelFormatAttribute)24,
	    kCGLPFAStencilSize, (CGLPixelFormatAttribute)8,
	    kCGLPFAAccelerated,
	    (CGLPixelFormatAttribute)0};
	CGLPixelFormatObj pf;
	GLint n;
	if(CGLChoosePixelFormat(attrs, &pf, &n) != kCGLNoError || !pf) return false;
	CGLContextObj ctx;
	if(CGLCreateContext(pf, nullptr, &ctx) != kCGLNoError) return false;
	CGLDestroyPixelFormat(pf);
	CGLSetCurrentContext(ctx);
	fprintf(stderr, "[PROBE] GL %s / %s\n", glGetString(GL_VERSION), glGetString(GL_RENDERER));

	const unsigned W = 2048, H = 2048; // room for resolution factors up to 4x
	glGenTextures(1, &g_fboTex);
	glBindTexture(GL_TEXTURE_2D, g_fboTex);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
	glGenRenderbuffers(1, &g_fboDepth);
	glBindRenderbuffer(GL_RENDERBUFFER, g_fboDepth);
	glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, W, H);
	glGenFramebuffers(1, &g_fbo);
	glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
	glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_fboTex, 0);
	glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_fboDepth);
	return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

static void WriteBmp(const std::string& path)
{
	unsigned w = g_fbW, h = g_fbH;
	std::vector<uint8_t> px(w * h * 4);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo);
	glReadPixels(0, 0, w, h, GL_BGRA, GL_UNSIGNED_BYTE, px.data());
	FILE* f = fopen(path.c_str(), "wb");
	if(!f) return;
	uint32_t imgSize = w * h * 4;
	uint8_t hdr[54] = {'B', 'M'};
	auto put32 = [&](int off, uint32_t v) { memcpy(hdr + off, &v, 4); };
	put32(2, 54 + imgSize);
	put32(10, 54);
	put32(14, 40);
	put32(18, w);
	put32(22, h); // bottom-up, like GL
	hdr[26] = 1;
	hdr[28] = 32;
	put32(34, imgSize);
	fwrite(hdr, 1, 54, f);
	fwrite(px.data(), 1, imgSize, f);
	fclose(f);
}

// EE block counts (patched core): nonzero entries as {u32 index, u32 size,
// u64 count}, index = (block start & 0x1FFFFFF) >> 2.
static int g_lastDumpFbp = -1;
static size_t g_capSize = 256 + 2 * 656 + 3 * 16384; // sizeof(SM2_VU1_CAP)

static void DumpBlocks(void* core, volatile uint64_t* ctr, uint64_t now)
{
	auto bb = static_cast<uint64_t*>(dlsym(core, "sm2_ee_bb"));
	auto sz = static_cast<uint16_t*>(dlsym(core, "sm2_ee_bb_size"));
	if(!bb || !sz) return;
	char name[64];
	snprintf(name, sizeof(name), "/bb.%08llu.bin", (unsigned long long)now);
	FILE* f = fopen((g_outDir + name).c_str(), "wb");
	if(!f) return;
	uint64_t vbl = ctr[2], dispfb = ctr[5], ee = ctr[0], vu1 = ctr[4];
	size_t n = 0;
	for(uint32_t i = 0; i < 0x800000; i++)
	{
		uint64_t c = bb[i];
		if(!c) continue;
		uint32_t rec[2] = {i, sz[i]};
		fwrite(rec, 4, 2, f);
		fwrite(&c, 8, 1, f);
		n++;
	}
	fclose(f);

	// counters, blend histogram and VU1 programs, as text beside the blocks
	snprintf(name, sizeof(name), "/gs.%08llu.txt", (unsigned long long)now);
	if(FILE* g = fopen((g_outDir + name).c_str(), "w"))
	{
		fprintf(g, "ctr");
		for(int i = 0; i < 32; i++) fprintf(g, " %llu", (unsigned long long)ctr[i]);
		fprintf(g, "\n");
		if(auto hist = static_cast<uint64_t*>(dlsym(core, "sm2_gs_alpha_hist")))
			for(int i = 0; i < 256; i++)
				if(hist[i]) fprintf(g, "alpha %02x %llu\n", i, (unsigned long long)hist[i]);
		struct Prog { uint32_t addr, code[4], pad; uint64_t starts, words; };
		auto progs = static_cast<Prog*>(dlsym(core, "sm2_vu1_prog"));
		auto nprog = static_cast<uint32_t*>(dlsym(core, "sm2_vu1_prog_n"));
		if(progs && nprog)
			for(uint32_t i = 0; i < *nprog; i++)
				fprintf(g, "vu1 %04x %08x%08x%08x%08x %llu %llu\n", progs[i].addr, progs[i].code[0], progs[i].code[1],
				        progs[i].code[2], progs[i].code[3], (unsigned long long)progs[i].starts, (unsigned long long)progs[i].words);
		struct Rt { uint32_t frame, scissor; uint64_t prims, pixels, blendPixels, texUses; };
		auto rts = static_cast<Rt*>(dlsym(core, "sm2_gs_rt"));
		auto nrt = static_cast<uint32_t*>(dlsym(core, "sm2_gs_rt_n"));
		if(rts && nrt)
			for(uint32_t i = 0; i < *nrt; i++)
				fprintf(g, "rt %08x %08x %llu %llu %llu %llu\n", rts[i].frame, rts[i].scissor, (unsigned long long)rts[i].prims,
				        (unsigned long long)rts[i].pixels, (unsigned long long)rts[i].blendPixels, (unsigned long long)rts[i].texUses);
		struct Watch { uint32_t prim, tex, alpha, pad; uint64_t count, pixels; };
		auto ws = static_cast<Watch*>(dlsym(core, "sm2_gs_watch"));
		auto nw = static_cast<uint32_t*>(dlsym(core, "sm2_gs_watch_n"));
		if(ws && nw)
			for(uint32_t i = 0; i < *nw; i++)
				fprintf(g, "watch %08x %08x %08x %llu %llu\n", ws[i].prim, ws[i].tex, ws[i].alpha,
				        (unsigned long long)ws[i].count, (unsigned long long)ws[i].pixels);
		fclose(g);
	}
	auto ncap = static_cast<uint32_t*>(dlsym(core, "sm2_vu1_cap_n"));
	auto caps = static_cast<uint8_t*>(dlsym(core, "sm2_vu1_cap"));
	if(ncap && caps && *ncap)
	{
		snprintf(name, sizeof(name), "/vu1cap.%08llu.bin", (unsigned long long)now);
		if(FILE* c = fopen((g_outDir + name).c_str(), "wb"))
		{
			fwrite(caps, g_capSize, *ncap, c);
			fclose(c);
			fprintf(stderr, "[VUCAP] %u captures of %zu bytes in %s\n", *ncap, g_capSize, name + 1);
		}
	}
	fprintf(stderr, "[BBDUMP] t=%llu file=%s blocks=%zu vbl=%llu dispfb=%llu ee=%llu vu1=%llu\n",
	        (unsigned long long)now, name + 1, n, (unsigned long long)vbl, (unsigned long long)dispfb,
	        (unsigned long long)ee, (unsigned long long)vu1);
}

// ---- main ----------------------------------------------------------------
#define CORE_FN(name) decltype(&name) p_##name = reinterpret_cast<decltype(&name)>(dlsym(core, #name))

int main(int argc, char** argv)
{
	if(argc < 4)
	{
		fprintf(stderr, "usage: %s <core.dylib> <disc.iso> <out_dir> [seconds]\n", argv[0]);
		return 2;
	}
	g_outDir = argv[3];
	double seconds = argc > 4 ? atof(argv[4]) : 600;
	g_sysDir = g_outDir + "/system";
	mkdir(g_sysDir.c_str(), 0755);
	mkdir((g_outDir + "/fb").c_str(), 0755);
	uint64_t shotEvery = getenv("SM2_SHOT_MS") ? strtoull(getenv("SM2_SHOT_MS"), nullptr, 10) : 3000;

	g_glLib = dlopen("/System/Library/Frameworks/OpenGL.framework/OpenGL", RTLD_LAZY);
	void* core = dlopen(argv[1], RTLD_NOW);
	if(!core)
	{
		fprintf(stderr, "dlopen: %s\n", dlerror());
		return 1;
	}
	CORE_FN(retro_set_environment);
	CORE_FN(retro_set_video_refresh);
	CORE_FN(retro_set_input_poll);
	CORE_FN(retro_set_input_state);
	CORE_FN(retro_set_audio_sample);
	CORE_FN(retro_set_audio_sample_batch);
	CORE_FN(retro_init);
	CORE_FN(retro_load_game);
	CORE_FN(retro_run);
	auto ctr = static_cast<volatile uint64_t*>(dlsym(core, "sm2_ctr"));
	if(!ctr) fprintf(stderr, "[PROBE] core has no sm2_ctr: counters off\n");

	if(!CreateContext())
	{
		fprintf(stderr, "[PROBE] GL context or FBO failed\n");
		return 1;
	}

	p_retro_set_environment(EnvCb);
	p_retro_set_video_refresh(VideoCb);
	p_retro_set_input_poll(InputPollCb);
	p_retro_set_input_state(InputStateCb);
	p_retro_set_audio_sample(AudioCb);
	p_retro_set_audio_sample_batch(AudioBatchCb);
	p_retro_init();
	retro_game_info gi = {};
	gi.path = argv[2];
	if(!p_retro_load_game(&gi))
	{
		fprintf(stderr, "[PROBE] load_game failed\n");
		return 1;
	}
	if(g_hw.context_reset) g_hw.context_reset();
	CORE_FN(retro_serialize_size);
	CORE_FN(retro_serialize);
	CORE_FN(retro_unserialize);
	std::string statePath = getenv("SM2_STATE") ? getenv("SM2_STATE") : g_outDir + "/state.bin";
	// SM2_VU1_CAP=addr:code0:count[:every[:waddr:wval]] (hex, hex, dec, dec,
	// hex, hex), armed by "vucap". waddr:wval: also require the micro memory
	// word at byte address waddr to be wval (programs sharing an entry).
	uint32_t capCount = 0;
	if(const char* spec = getenv("SM2_VU1_CAP"))
	{
		unsigned addr = 0, code = 0, count = 0, every = 1, waddr = 0, wval = 0;
		int nf = sscanf(spec, "%x:%x:%u:%u:%x:%x", &addr, &code, &count, &every, &waddr, &wval);
		*static_cast<volatile int32_t*>(dlsym(core, "sm2_vu1_cap_waddr")) = nf >= 6 ? static_cast<int32_t>(waddr) : -1;
		*static_cast<volatile uint32_t*>(dlsym(core, "sm2_vu1_cap_wval")) = wval;
		*static_cast<volatile int32_t*>(dlsym(core, "sm2_vu1_cap_addr")) = addr;
		*static_cast<volatile uint32_t*>(dlsym(core, "sm2_vu1_cap_code")) = code;
		*static_cast<volatile uint32_t*>(dlsym(core, "sm2_vu1_cap_every")) = every;
		capCount = count;
	}

	g_t0 = Clock::now();
	uint64_t nextShot = shotEvery, nextReport = 1000, nextPadPoll = 0;
	uint64_t shotFrames = getenv("SM2_SHOT_FRAMES") ? strtoull(getenv("SM2_SHOT_FRAMES"), nullptr, 10) : 0;
	uint64_t maxFrames = getenv("SM2_FRAMES") ? strtoull(getenv("SM2_FRAMES"), nullptr, 10) : 0;
	uint64_t frameNo = 0;
	if(shotFrames) shotEvery = 0;
	while(NowMs() < seconds * 1000 && (!maxFrames || frameNo < maxFrames))
	{
		uint64_t now = NowMs();
		if(now >= nextPadPoll)
		{
			PollPadFile();
			nextPadPoll = now + 200;
		}
		StepPad();
		glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
		p_retro_run();
		frameNo++;
		g_vframes++;
		// GS draw sequence: armed for SM2_GSSEQ_FRAMES retro_run calls (default
		// 12, ~6 game frames) or until the core's buffer is full
		{
			static uint64_t seqEnd, seqC0[4];
			auto arm = static_cast<volatile int32_t*>(dlsym(core, "sm2_gs_seq_arm"));
			auto n = static_cast<volatile uint32_t*>(dlsym(core, "sm2_gs_seq_n"));
			if(arm && n && g_gsseqRequested)
			{
				*n = 0;
				*arm = 1;
				seqEnd = frameNo + (getenv("SM2_GSSEQ_FRAMES") ? strtoull(getenv("SM2_GSSEQ_FRAMES"), nullptr, 10) : 12);
				g_gsseqRequested = false;
				if(ctr) seqC0[0] = ctr[2], seqC0[1] = ctr[5], seqC0[2] = ctr[6], seqC0[3] = ctr[7];
				fprintf(stderr, "[GSSEQ] armed at frame %llu\n", (unsigned long long)frameNo);
			}
			if(arm && n && *arm && (frameNo >= seqEnd || *n >= 16384))
			{
				*arm = 0;
				struct Seq { uint32_t frame, zbuf, test, tex, alpha, prim, fbtex, count; uint64_t pixels; };
				auto seq = static_cast<Seq*>(dlsym(core, "sm2_gs_seq"));
				char name[64];
				snprintf(name, sizeof(name), "/gsseq.%08llu.txt", (unsigned long long)NowMs());
				if(FILE* g = seq ? fopen((g_outDir + name).c_str(), "w") : nullptr)
				{
					fprintf(g, "# frame zbuf test tex alpha prim fbtex count pixels\n");
					for(uint32_t i = 0; i < *n; i++)
						fprintf(g, "%08x %08x %08x %08x %05x %06x %x %u %llu\n", seq[i].frame, seq[i].zbuf, seq[i].test, seq[i].tex, seq[i].alpha,
						        seq[i].prim, seq[i].fbtex, seq[i].count, (unsigned long long)seq[i].pixels);
					fclose(g);
				}
				fprintf(stderr, "[GSSEQ] %u entries in %s; during it: %llu retro_run calls, %llu vblanks, %llu DISPFB changes, %llu triangles, %llu sprites\n",
				        *n, name + 1, (unsigned long long)(getenv("SM2_GSSEQ_FRAMES") ? strtoull(getenv("SM2_GSSEQ_FRAMES"), nullptr, 10) : 12),
				        (unsigned long long)(ctr ? ctr[2] - seqC0[0] : 0), (unsigned long long)(ctr ? ctr[5] - seqC0[1] : 0),
				        (unsigned long long)(ctr ? ctr[6] - seqC0[2] : 0), (unsigned long long)(ctr ? ctr[7] - seqC0[3] : 0));
			}
		}
		if(shotFrames && g_haveFrame && frameNo % shotFrames == 0)
		{
			char name[64];
			static auto vblanks = static_cast<volatile uint64_t*>(dlsym(core, "sm2_ctr"));
			if(getenv("SM2_SHOT_VBL")) snprintf(name, sizeof(name), "/fb/n%07llu.v%llu.bmp", (unsigned long long)frameNo, (unsigned long long)vblanks[2]); // with the vertical blanks gone by
			else snprintf(name, sizeof(name), "/fb/n%07llu.bmp", (unsigned long long)frameNo);
			WriteBmp(g_outDir + name);
		}
		now = NowMs();
		std::string trigger = g_outDir + "/shot";
		bool forced = access(trigger.c_str(), F_OK) == 0 || g_shotRequested;
		if(g_haveFrame && (forced || (shotEvery && now >= nextShot)))
		{
			char name[64];
			snprintf(name, sizeof(name), "/fb/f%08llu.bmp", (unsigned long long)now);
			WriteBmp(g_outDir + name);
			if(forced) unlink(trigger.c_str());
			g_shotRequested = false;
			nextShot = now + shotEvery;
		}
		static auto stateStart = reinterpret_cast<void (*)(const char*, int)>(dlsym(core, "sm2_state_start"));
		static auto stateDone = reinterpret_cast<int (*)()>(dlsym(core, "sm2_state_done"));
		if(stateStart)
		{
			if(g_saveRequested || g_loadRequested) stateStart(statePath.c_str(), g_loadRequested), g_saveRequested = g_loadRequested = false;
			if(int r = stateDone(); r >= 0) fprintf(stderr, "[STATE] %s at frame %llu\n", r ? "ok" : "FAILED", static_cast<unsigned long long>(frameNo));
		}
		else if(g_saveRequested || g_loadRequested)
		{
			size_t size = p_retro_serialize_size();
			std::vector<uint8_t> buf(size);
			if(g_saveRequested)
			{
				bool ok = p_retro_serialize(buf.data(), size);
				if(FILE* f = fopen(statePath.c_str(), "wb"))
				{
					fwrite(buf.data(), 1, size, f);
					fclose(f);
				}
				fprintf(stderr, "[STATE] save %s -> %s\n", ok ? "ok" : "FAILED", statePath.c_str());
			}
			else
			{
				FILE* f = fopen(statePath.c_str(), "rb");
				size_t got = f ? fread(buf.data(), 1, size, f) : 0;
				if(f) fclose(f);
				bool ok = got && p_retro_unserialize(buf.data(), got);
				fprintf(stderr, "[STATE] load %s <- %s\n", ok ? "ok" : "FAILED", statePath.c_str());
			}
			g_saveRequested = g_loadRequested = false;
		}
		// render target readbacks, one base page at a time
		{
			static std::vector<int> pending;
			auto want = static_cast<volatile int32_t*>(dlsym(core, "sm2_gs_dump_fbp"));
			auto dw = static_cast<volatile int32_t*>(dlsym(core, "sm2_gs_dump_w"));
			auto dh = static_cast<volatile int32_t*>(dlsym(core, "sm2_gs_dump_h"));
			auto dbuf = static_cast<uint8_t*>(dlsym(core, "sm2_gs_dump_buf"));
			if(g_fbdumpRequested && want && getenv("SM2_FBDUMP"))
			{
				pending.clear();
				for(const char* p = getenv("SM2_FBDUMP"); *p;)
				{
					// entries "fbp" or "fbp:psm" (psm: 0 CT32, 1 CT24, 2 CT16)
					int fbp = atoi(p), psm = -1;
					while(*p && *p != ',' && *p != ':') p++;
					if(*p == ':') psm = atoi(++p);
					pending.push_back(fbp | ((psm + 1) << 16));
					while(*p && *p != ',') p++;
					if(*p) p++;
				}
				g_fbdumpRequested = false;
			}
			if(want && dw && *dw > 0)
			{
				int w = *dw, h = *dh;
				char name[64];
				snprintf(name, sizeof(name), "/fb/rt%03d_%08llu.bmp", g_lastDumpFbp, (unsigned long long)now);
				if(FILE* f = fopen((g_outDir + name).c_str(), "wb"))
				{
					uint32_t rowBytes = (w * 3 + 3) & ~3u, dataSize = rowBytes * h;
					uint8_t hdr[54] = {'B', 'M'};
					*reinterpret_cast<uint32_t*>(hdr + 2) = 54 + dataSize;
					*reinterpret_cast<uint32_t*>(hdr + 10) = 54;
					*reinterpret_cast<uint32_t*>(hdr + 14) = 40;
					*reinterpret_cast<int32_t*>(hdr + 18) = w;
					*reinterpret_cast<int32_t*>(hdr + 22) = h;
					*reinterpret_cast<uint16_t*>(hdr + 26) = 1;
					*reinterpret_cast<uint16_t*>(hdr + 28) = 24;
					*reinterpret_cast<uint32_t*>(hdr + 34) = dataSize;
					fwrite(hdr, 1, 54, f);
					std::vector<uint8_t> row(rowBytes);
					for(int y = 0; y < h; y++)
					{
						const uint8_t* src = dbuf + y * w * 4;
						for(int x = 0; x < w; x++)
						{
							row[x * 3 + 0] = src[x * 4 + 2];
							row[x * 3 + 1] = src[x * 4 + 1];
							row[x * 3 + 2] = src[x * 4 + 0];
						}
						fwrite(row.data(), 1, rowBytes, f);
					}
					fclose(f);
				}
				{
					uint64_t asum = 0;
					for(int i = 0; i < w * h; i++) asum += dbuf[i * 4 + 3];
					fprintf(stderr, "[FBDUMP] mean alpha %.1f\n", (double)asum / (w * h));
				}
				fprintf(stderr, "[FBDUMP] fbp %d %dx%d -> %s\n", g_lastDumpFbp, w, h, name + 1);
				*dw = 0;
			}
			if(want && *want < 0 && !pending.empty() && (!dw || *dw == 0))
			{
				g_lastDumpFbp = pending.front() & 0xFFFF;
				if(auto psm = static_cast<volatile int32_t*>(dlsym(core, "sm2_gs_dump_psm"))) *psm = (pending.front() >> 16) - 1;
				if(auto mode = static_cast<volatile int32_t*>(dlsym(core, "sm2_gs_dump_mode")))
					*mode = getenv("SM2_FBDUMP_MODE") ? atoi(getenv("SM2_FBDUMP_MODE")) : 0;
				pending.erase(pending.begin());
				*want = g_lastDumpFbp;
			}
		}
		if(g_vucapRequested)
		{
			if(auto left = static_cast<volatile uint32_t*>(dlsym(core, "sm2_vu1_cap_left"))) *left = capCount;
			fprintf(stderr, "[VUCAP] armed for %u runs\n", capCount);
			g_vucapRequested = false;
		}
		if(g_eecapRequested)
		{
			if(auto arm = static_cast<volatile uint32_t*>(dlsym(core, "sm2_ee_cap_arm"))) *arm = 1;
			fprintf(stderr, "[EECAP] armed\n");
			g_eecapRequested = false;
		}
		std::string bbTrigger = g_outDir + "/bb";
		if(ctr && (g_bbRequested || access(bbTrigger.c_str(), F_OK) == 0))
		{
			DumpBlocks(core, ctr, now);
			unlink(bbTrigger.c_str());
			g_bbRequested = false;
		}
		if(ctr && now >= nextReport)
		{
			fprintf(stderr, "[PROBE] t=%llu video=%llu ee=%llu idle=%llu vbl=%llu vu0=%llu vu1=%llu dispfb=%llu tri=%llu spr=%llu line=%llu iop=%llu iopidle=%llu sio2rd=%llu sio2prs=%llu hlepad=%llu inq=%llu inhit=%llu\n",
			        (unsigned long long)now, (unsigned long long)g_videoFrames,
			        (unsigned long long)ctr[0], (unsigned long long)ctr[1], (unsigned long long)ctr[2],
			        (unsigned long long)ctr[3], (unsigned long long)ctr[4], (unsigned long long)ctr[5],
			        (unsigned long long)ctr[6], (unsigned long long)ctr[7], (unsigned long long)ctr[8],
			        (unsigned long long)ctr[9], (unsigned long long)ctr[10],
			        (unsigned long long)ctr[11], (unsigned long long)ctr[12], (unsigned long long)ctr[13],
			        (unsigned long long)g_inputQueries, (unsigned long long)g_inputHits);
			nextReport = now + 1000;
		}
	}
	fprintf(stderr, "[PROBE] done after %.0f s\n", seconds);
	_exit(0); // the core's VM thread is still running; skip teardown
}
