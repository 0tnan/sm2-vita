// GXM basics for the PS Vita host: context, GPU memory, shaders compiled on
// the console (ur0:data/libshacccg.suprx) and cached on the memory card.
#pragma once
#include <psp2/gxm.h>
#include <psp2/kernel/sysmem.h>
#include <cstddef>
#include <cstdint>
#include <map>

void HostLog(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

namespace Gxm
{
	enum
	{
		SCREEN_W = 960,
		SCREEN_H = 544,
		SCREEN_BUFFERS = 3,
	};

	struct SHOWN // an image for the screen
	{
		void* base;
		int32_t refreshes; // how many the game made it for; 0: not known, as soon as it is ready
	};
	struct PACING // since the last look at it, for the log
	{
		uint32_t images, paced, late, lateBy, held, sooner, rounds; // rounds: of the console's count of refreshes
	};
	extern PACING g_pacing;
	extern unsigned g_refreshAhead; // tests

	// first-fit allocator over one GPU-mapped block
	class CHeap
	{
	public:
		bool Init(const char* name, SceKernelMemBlockType type, size_t bytes, unsigned attribs);
		void* Alloc(size_t bytes, size_t align = 64);
		void Free(void* ptr);
		size_t GetUsed() const { return m_used; }
		size_t GetSize() const { return m_size; }

	private:
		uint8_t* m_base = nullptr;
		size_t m_size = 0, m_used = 0;
		std::map<uint8_t*, size_t> m_free, m_live;
	};

	struct SHADER
	{
		SceGxmProgram* program = nullptr;
		SceGxmShaderPatcherId id = nullptr;
	};

	bool Init(const char* shaderCacheDir);
	SHADER LoadShader(const char* name, const char* source, bool fragment);

	extern SceGxmContext* context;
	extern SceGxmShaderPatcher* patcher;
	extern CHeap vram;   // CDRAM: targets, textures
	extern CHeap shared; // uncached main memory: vertices, indices, palettes
}
