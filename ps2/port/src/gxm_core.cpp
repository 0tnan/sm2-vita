#include "gxm_core.h"
#include "bench.h"
#include <psp2/display.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/modulemgr.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/shacccg.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>

#define SHACCCG_PATH "ur0:data/libshacccg.suprx"

namespace Gxm
{
	SceGxmContext* context = nullptr;
	SceGxmShaderPatcher* patcher = nullptr;
	CHeap vram, shared;
	static char g_cacheDir[128];
	static bool g_compilerReady = false;
	static SceShaccCgSourceFile g_source;

	static size_t Align(size_t v, size_t a) { return (v + a - 1) & ~(a - 1); }

	bool CHeap::Init(const char* name, SceKernelMemBlockType type, size_t bytes, unsigned attribs)
	{
		bytes = Align(bytes, type == SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW ? 256 * 1024 : type == SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW ? 1024 * 1024 : 4096);
		SceUID uid = sceKernelAllocMemBlock(name, type, bytes, nullptr);
		void* base = nullptr;
		int r = uid;
		if(uid >= 0) r = sceKernelGetMemBlockBase(uid, &base);
		if(r >= 0) r = sceGxmMapMemory(base, bytes, static_cast<SceGxmMemoryAttribFlags>(attribs));
		if(r < 0)
		{
			HostLog("[GXM] heap %s (%u KB): %08X", name, static_cast<unsigned>(bytes / 1024), r);
			if(uid >= 0) sceKernelFreeMemBlock(uid);
			return false;
		}
		m_base = static_cast<uint8_t*>(base);
		m_size = bytes;
		m_free[m_base] = bytes;
		return true;
	}

	void* CHeap::Alloc(size_t bytes, size_t align)
	{
		bytes = Align(bytes, 64);
		for(auto it = m_free.begin(); it != m_free.end(); ++it)
		{
			auto start = it->first;
			auto end = start + it->second;
			auto ptr = reinterpret_cast<uint8_t*>(Align(reinterpret_cast<uintptr_t>(start), align));
			if(ptr + bytes > end) continue;
			m_free.erase(it);
			if(ptr > start) m_free[start] = ptr - start;
			if(ptr + bytes < end) m_free[ptr + bytes] = end - (ptr + bytes);
			m_live[ptr] = bytes;
			m_used += bytes;
			return ptr;
		}
		return nullptr;
	}

	void CHeap::Free(void* p)
	{
		auto live = m_live.find(static_cast<uint8_t*>(p));
		if(live == m_live.end()) return;
		auto base = live->first;
		auto size = live->second;
		m_used -= size;
		m_live.erase(live);
		auto next = m_free.lower_bound(base);
		if(next != m_free.end() && base + size == next->first)
		{
			size += next->second;
			next = m_free.erase(next);
		}
		if(next != m_free.begin())
		{
			auto prev = std::prev(next);
			if(prev->first + prev->second == base)
			{
				prev->second += size;
				return;
			}
		}
		m_free[base] = size;
	}

	// free video memory in bytes, 0 when unknown
	static size_t LogFreeMemory(const char* when)
	{
		SceKernelFreeMemorySizeInfo info = {};
		info.size = sizeof(info);
		int r = sceKernelGetFreeMemorySize(&info);
		if(r < 0)
		{
			HostLog("[GXM] free memory: %08X", r);
			return 0;
		}
		HostLog("[GXM] free memory %s: main %d KB, video %d KB, contiguous %d KB", when, info.size_user / 1024, info.size_cdram / 1024, info.size_phycont / 1024);
		return info.size_cdram;
	}

	static void* MapUsse(size_t bytes, bool fragment, unsigned* offset)
	{
		SceUID uid = sceKernelAllocMemBlock("usse", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, Align(bytes, 4096), nullptr);
		void* base = nullptr;
		if(uid < 0 || sceKernelGetMemBlockBase(uid, &base) < 0)
		{
			HostLog("[GXM] shader memory: %08X", uid);
			return nullptr;
		}
		int r = fragment ? sceGxmMapFragmentUsseMemory(base, Align(bytes, 4096), offset) : sceGxmMapVertexUsseMemory(base, Align(bytes, 4096), offset);
		if(r < 0) HostLog("[GXM] shader memory: %08X", r);
		return r < 0 ? nullptr : base;
	}

	static void* HostAlloc(void*, unsigned size) { return malloc(size); }
	static void HostFree(void*, void* ptr) { free(ptr); }

	// The images come when they are ready, but each one was made for a whole number of refreshes of the screen after the one before
	// (HostPace.h): it waits for its turn, and what moves goes at an even speed. A late one is shown at once and those after it
	// follow from there; when they have all been early for a while, they come one refresh sooner again.
	PACING g_pacing;
	// The console counts the refreshes on 16 bits: the count goes back to 0 every 18 min 13 s. (Up to 0.50 an image then waited for
	// a number that never came, and the game stopped for good.) Only for the display's thread
	unsigned g_refreshAhead = 0; // tests, option compteurs
	static int Refreshes()
	{
		static uint16_t last = 0;
		static int total = 0;
		const uint16_t now = static_cast<uint16_t>(sceDisplayGetVcount() + g_refreshAhead);
		if(now < last) g_pacing.rounds++;
		total += static_cast<uint16_t>(now - last);
		last = now;
		return total;
	}
	static void HoldImage(int refreshes)
	{
		enum { MOST = 2, CALM = 24 }; // refreshes that an image may wait; images
		static int turn = 0, calm = 0, shown = 0; // the refresh of the image before
		const int soonest = std::max(Refreshes() + 1, shown + 1);
		g_pacing.images++;
		if(!refreshes || turn + refreshes > soonest + 8 || turn + refreshes < soonest - 30) turn = soonest, calm = 0;
		else
		{
			turn += refreshes;
			g_pacing.paced++;
			if(turn < soonest) g_pacing.late++, g_pacing.lateBy += soonest - turn, turn = soonest, calm = 0;
			else if(turn == soonest) calm = 0;
			else if(++calm >= CALM) turn--, calm = 0, g_pacing.sooner++;
			turn = std::min(turn, soonest + MOST);
		}
		g_pacing.held += turn - soonest;
		for(int i = 0; i < MOST + 2 && turn - Refreshes() > 1; i++) sceDisplayWaitVblankStart(); // never more, whatever the count says
		shown = turn;
	}

	// runs on GXM's display thread once the GPU is done with the image
	static void DisplayCallback(const void* data)
	{
		SceDisplayFrameBuf fb = {};
		fb.size = sizeof(fb);
		const auto& shown = *static_cast<const SHOWN*>(data);
		fb.base = shown.base;
		fb.pitch = SCREEN_W;
		fb.pixelformat = SCE_DISPLAY_PIXELFORMAT_A8B8G8R8;
		fb.width = SCREEN_W;
		fb.height = SCREEN_H;
		HoldImage(shown.refreshes);
		sceDisplaySetFrameBuf(&fb, SCE_DISPLAY_SETBUF_NEXTFRAME);
		sceDisplayWaitVblankStart(); // the image it replaces is free from here
		if(g_bench.on) BenchShown(fb.base);
	}

#define TRY(call) \
	do \
	{ \
		int r_ = (call); \
		if(r_ < 0) \
		{ \
			HostLog("[GXM] %s: %08X", #call, r_); \
			return false; \
		} \
	} while(0)

	bool Init(const char* shaderCacheDir)
	{
		snprintf(g_cacheDir, sizeof(g_cacheDir), "%s", shaderCacheDir);
		sceIoMkdir(g_cacheDir, 0777);

		SceGxmInitializeParams ip = {};
		ip.displayQueueMaxPendingCount = SCREEN_BUFFERS - 1;
		ip.displayQueueCallback = DisplayCallback;
		ip.displayQueueCallbackDataSize = sizeof(SHOWN);
		ip.parameterBufferSize = SCE_GXM_DEFAULT_PARAMETER_BUFFER_SIZE;
		LogFreeMemory("before GXM");
		TRY(sceGxmInitialize(&ip));

		// what is left depends on the console and on GXM's own buffers (the
		// parameter buffer comes out of the video memory)
		const unsigned rw = SCE_GXM_MEMORY_ATTRIB_RW;
		const size_t MB = 1024 * 1024;
		size_t want = 104 * MB;
		if(size_t left = LogFreeMemory("after GXM's start")) want = std::min(want, left & ~(256 * 1024 - 1));
		while(!vram.Init("vram", SCE_KERNEL_MEMBLOCK_TYPE_USER_CDRAM_RW, want, rw))
		{
			if(want <= 40 * MB) return false;
			want -= 4 * MB;
		}
		if(!shared.Init("gpu_shared", SCE_KERNEL_MEMBLOCK_TYPE_USER_RW_UNCACHE, 52 * MB, rw) &&
		   !shared.Init("gpu_shared", SCE_KERNEL_MEMBLOCK_TYPE_USER_MAIN_PHYCONT_NC_RW, 24 * MB, rw)) return false;
		HostLog("[GXM] %u KB of video memory, %u KB shared", static_cast<unsigned>(vram.GetSize() / 1024), static_cast<unsigned>(shared.GetSize() / 1024));

		unsigned ringOffset = 0;
		SceGxmContextParams cp = {};
		cp.hostMem = malloc(SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE);
		cp.hostMemSize = SCE_GXM_MINIMUM_CONTEXT_HOST_MEM_SIZE;
		cp.vdmRingBufferMemSize = SCE_GXM_DEFAULT_VDM_RING_BUFFER_SIZE;
		cp.vdmRingBufferMem = shared.Alloc(cp.vdmRingBufferMemSize, 4096);
		cp.vertexRingBufferMemSize = SCE_GXM_DEFAULT_VERTEX_RING_BUFFER_SIZE;
		cp.vertexRingBufferMem = shared.Alloc(cp.vertexRingBufferMemSize, 4096);
		cp.fragmentRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_RING_BUFFER_SIZE;
		cp.fragmentRingBufferMem = shared.Alloc(cp.fragmentRingBufferMemSize, 4096);
		cp.fragmentUsseRingBufferMemSize = SCE_GXM_DEFAULT_FRAGMENT_USSE_RING_BUFFER_SIZE;
		cp.fragmentUsseRingBufferMem = MapUsse(cp.fragmentUsseRingBufferMemSize, true, &ringOffset);
		cp.fragmentUsseRingBufferOffset = ringOffset;
		if(!cp.vdmRingBufferMem || !cp.vertexRingBufferMem || !cp.fragmentRingBufferMem || !cp.fragmentUsseRingBufferMem) return false;
		TRY(sceGxmCreateContext(&cp, &context));

		const size_t usse = 512 * 1024;
		unsigned vertexOffset = 0, fragmentOffset = 0;
		SceGxmShaderPatcherParams pp = {};
		pp.hostAllocCallback = HostAlloc;
		pp.hostFreeCallback = HostFree;
		pp.bufferMemSize = usse;
		pp.bufferMem = shared.Alloc(usse, 4096);
		pp.vertexUsseMemSize = usse;
		pp.vertexUsseMem = MapUsse(usse, false, &vertexOffset);
		pp.vertexUsseOffset = vertexOffset;
		pp.fragmentUsseMemSize = usse;
		pp.fragmentUsseMem = MapUsse(usse, true, &fragmentOffset);
		pp.fragmentUsseOffset = fragmentOffset;
		if(!pp.bufferMem || !pp.vertexUsseMem || !pp.fragmentUsseMem) return false;
		TRY(sceGxmShaderPatcherCreate(&pp, &patcher));
		LogFreeMemory("at the end");
		return true;
	}

	static SceShaccCgSourceFile* OpenSource(const char*, const SceShaccCgSourceLocation*, const SceShaccCgCompileOptions*, const char**)
	{
		return &g_source;
	}

	static bool StartCompiler()
	{
		if(g_compilerReady) return true;
		SceUID mod = sceKernelLoadStartModule(SHACCCG_PATH, 0, nullptr, 0, nullptr, nullptr);
		if(mod < 0)
		{
			HostLog("[GXM] %s: %08X (shader compiler missing: install ShaRKF00D)", SHACCCG_PATH, mod);
			return false;
		}
		sceShaccCgSetDefaultAllocator([](unsigned int n) -> void* { return malloc(n); }, [](void* p) { free(p); });
		g_compilerReady = true;
		return true;
	}

	static uint32_t Hash(const char* s)
	{
		uint32_t h = 2166136261u;
		for(; *s; s++) h = (h ^ static_cast<uint8_t>(*s)) * 16777619u;
		return h;
	}

	// The programs compiled beforehand (shacc/), all in one file (shacc/pack.py), read at the first call. One by one, when each is
	// needed, the memory card makes the image wait for 60 to 120 ms
	static const SceGxmProgram* FromPack(const char* name)
	{
		struct ENTRY { char name[48]; uint32_t place, size; };
		static struct PACK
		{
			char* data = nullptr;
			uint32_t count = 0;
			PACK()
			{
				SceUID f = sceIoOpen("app0:shaders.bin", SCE_O_RDONLY, 0);
				if(f < 0) return;
				const long size = sceIoLseek32(f, 0, SCE_SEEK_END);
				sceIoLseek32(f, 0, SCE_SEEK_SET);
				if(size > 8) data = static_cast<char*>(memalign(64, size));
				if(data && sceIoRead(f, data, size) == size && !memcmp(data, "SHDR", 4)) memcpy(&count, data + 4, 4);
				if(count > (size - 8) / sizeof(ENTRY)) count = 0;
				sceIoClose(f);
				HostLog("[GXM] %u programs in the package, %ld KB", static_cast<unsigned>(count), size >> 10);
			}
		} pack;
		auto entries = reinterpret_cast<const ENTRY*>(pack.data + 8);
		uint32_t low = 0, high = pack.count;
		while(low < high)
		{
			const uint32_t middle = (low + high) / 2;
			const int c = strncmp(name, entries[middle].name, sizeof(entries->name));
			if(!c) return reinterpret_cast<const SceGxmProgram*>(pack.data + entries[middle].place);
			c < 0 ? high = middle : low = middle + 1;
		}
		return nullptr;
	}

	SHADER LoadShader(const char* name, const char* source, bool fragment)
	{
		SHADER result;
		char path[192];
		snprintf(path, sizeof(path), "%s_%08x", name, static_cast<unsigned>(Hash(source)));
		if(auto p = FromPack(path); p && sceGxmProgramCheck(p) >= 0) result.program = const_cast<SceGxmProgram*>(p);
		else HostLog("[GXM] %s is not in the package", path);
		// the names carry the source's hash: an edited shader is compiled again.
		// First the ones compiled beforehand (shacc/), then the console's own
		for(int place = 0; place < 2 && !result.program; place++)
		{
			snprintf(path, sizeof(path), "%s/%s_%08x.gxp", place ? g_cacheDir : "app0:shaders", name, static_cast<unsigned>(Hash(source)));
			FILE* f = fopen(path, "rb");
			if(!f) continue;
			fseek(f, 0, SEEK_END);
			long size = ftell(f);
			fseek(f, 0, SEEK_SET);
			auto data = size > 0 ? static_cast<SceGxmProgram*>(malloc(size)) : nullptr;
			if(data && fread(data, 1, size, f) == static_cast<size_t>(size) && sceGxmProgramCheck(data) >= 0)
				result.program = data;
			else
				free(data);
			fclose(f);
		}
		if(!result.program)
		{
			if(!StartCompiler()) return result;
			SceShaccCgCallbackList callbacks;
			sceShaccCgInitializeCallbackList(&callbacks, SCE_SHACCCG_TRIVIAL);
			callbacks.openFile = OpenSource;
			g_source.fileName = "<built-in>";
			g_source.text = source;
			g_source.size = strlen(source);
			SceShaccCgCompileOptions options;
			sceShaccCgInitializeCompileOptions(&options);
			options.mainSourceFile = g_source.fileName;
			options.targetProfile = fragment ? SCE_SHACCCG_PROFILE_FP : SCE_SHACCCG_PROFILE_VP;
			options.entryFunctionName = "main";
			options.useFx = 1;
			options.locale = SCE_SHACCCG_ENGLISH;
			options.optimizationLevel = 3;
			HostLog("[GXM] compiling %s", name);
			auto output = sceShaccCgCompileProgram(&options, &callbacks, 0);
			for(int i = 0; output && i < output->diagnosticCount; i++)
			{
				auto& d = output->diagnostics[i];
				if(d.level == SCE_SHACCCG_DIAGNOSTIC_LEVEL_ERROR)
					HostLog("[GXM] %s line %d: %s", name, d.location ? static_cast<int>(d.location->lineNumber) : -1, d.message);
			}
			if(output && output->programData)
			{
				result.program = static_cast<SceGxmProgram*>(malloc(output->programSize));
				memcpy(result.program, output->programData, output->programSize);
				if(FILE* f = fopen(path, "wb"))
				{
					fwrite(output->programData, 1, output->programSize, f);
					fclose(f);
				}
			}
			if(output) sceShaccCgDestroyCompileOutput(output);
			if(!result.program) return result;
		}
		int r = sceGxmShaderPatcherRegisterProgram(patcher, result.program, &result.id);
		if(r < 0)
		{
			HostLog("[GXM] register %s: %08X", name, r);
			result.program = nullptr;
		}
		return result;
	}
}
