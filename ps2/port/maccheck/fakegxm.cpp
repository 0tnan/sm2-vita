#include <array>
#include <atomic>
#include <map>
#include <tuple>
#include <string>
// Software GXM for the Mac check (see inc/psp2/gxm.h). Fragment programs are
// the formulas of gs_shaders.h, selected by the same key.
#include "../src/gxm_core.h"
#include "../src/gs_shaders.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>
#ifdef __APPLE__
#include <dispatch/dispatch.h>
#else
#include <thread>
#endif

void HostLog(const char* fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vfprintf(stderr, fmt, ap);
	va_end(ap);
	fputc('\n', stderr);
}
void HostThreadStart(const char*) {}

std::mutex g_screenMutex;
std::vector<uint32_t> g_screen;

namespace Gxm
{
	SceGxmContext* context = nullptr;
	SceGxmShaderPatcher* patcher = nullptr;
	CHeap vram, shared;
	bool CHeap::Init(const char*, SceKernelMemBlockType, size_t bytes, unsigned)
	{
		m_base = static_cast<uint8_t*>(aligned_alloc(4096, bytes));
		m_size = bytes;
		m_free[m_base] = bytes;
		return true;
	}
	void* CHeap::Alloc(size_t bytes, size_t align)
	{
		bytes = (bytes + 63) & ~size_t(63);
		for(auto it = m_free.begin(); it != m_free.end(); ++it)
		{
			auto start = it->first, end = start + it->second;
			auto ptr = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(start) + align - 1) & ~(align - 1));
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
		assert(live != m_live.end());
		auto base = live->first;
		auto size = live->second;
		m_used -= size;
		m_live.erase(live);
		memset(base, 0xCD, size); // reads after free show
		auto next = m_free.lower_bound(base);
		if(next != m_free.end() && base + size == next->first) size += next->second, next = m_free.erase(next);
		if(next != m_free.begin())
		{
			auto prev = std::prev(next);
			if(prev->first + prev->second == base) { prev->second += size; return; }
		}
		m_free[base] = size;
	}
	bool Init(const char*)
	{
		vram.Init("vram", 0, (getenv("VRAM") ? atoi(getenv("VRAM")) : 80) << 20, 0);
		shared.Init("shared", 0, 52 << 20, 0);
		shared.Alloc((128 + 2048 + 512 + 512) << 10, 4096); // the console's ring buffers
		return true;
	}
	SHADER LoadShader(const char* name, const char*, bool)
	{
		SHADER s;
		// a compiler that does not know FRAGCOLOR
		if(getenv("NOFRAGCOLOR") && !strncmp(name, "gs_fs_", 6) && (strtoul(name + 6, nullptr, 16) & 0x10400) == 0x400) return s;
		auto p = new SceGxmProgram{0, 0};
		if(!strncmp(name, "gs_fs_", 6)) p->kind = 1, p->key = strtoul(name + 6, nullptr, 16);
		else if(!strcmp(name, "gs_smoke_fs")) p->kind = 16, p->key = 0x10c09;
		else if(!strcmp(name, "gs_smoke_test_fs")) p->kind = 16, p->key = 0x13409;
		else if(!strcmp(name, "present_vs")) p->kind = 2;
		else if(!strcmp(name, "gs_mesh_vs")) p->kind = 4;
		else if(!strcmp(name, "gs_scene_vs")) p->kind = 5;
		else if(!strcmp(name, "gs_box_vs")) p->kind = 6;
		else if(!strcmp(name, "gs_people_vs")) p->kind = 7;
		else if(!strcmp(name, "gs_building_vs")) p->kind = 8;
		else if(!strcmp(name, "gs_mirror_vs")) p->kind = 9;
		else if(!strcmp(name, "present_fs")) p->kind = 3;
		else if(!strcmp(name, "shadow_depth_fs")) p->kind = 10;
		else if(!strcmp(name, "shadow_mask_fs")) p->kind = 11;
		else if(!strcmp(name, "shadow_soft_fs")) p->kind = 12;
		else if(!strcmp(name, "shadow_more_vs")) p->kind = 13;
		else if(!strcmp(name, "shadow_less_vs")) p->kind = 14;
		s.program = p;
		s.id = p;
		return s;
	}
}

static const char* g_names[] = {"uScale", "uDepth", "uTexSize", "uClamp", "uMisc", "uFog", "uBlendAB", "uBlendCD", "uScissor", "uMask", "aPos", "aCol", "aStq", "aFog", "uPlace", "uFogs", "aDepth", "aNormal", "aSt", "uMesh", "aBase", "aSize", "aTex", "aCorner", "aPick", "aSide"};
static SceGxmProgramParameter g_params[26];
static float g_vu[48][4], g_fu[16][4]; // uMesh is the last uniform, and has MESH_CONSTANTS::COUNT of them (22)
static struct
{
	const SceGxmColorSurface* color;
	const SceGxmDepthStencilSurface* depth;
	bool open;
	const SceGxmFragmentProgram* fp;
	const SceGxmVertexProgram* vp;
	SceGxmTexture tex;
	const uint8_t *streams[3];
	const float (*bones)[4]; // the vertex program's uniform buffer 0
	unsigned wrap = 0; // indices of each instance
	SceGxmDepthFunc func;
	int dwrite;
	unsigned stencilRef = 0;
	SceGxmStencilFunc stencilFunc = SCE_GXM_STENCIL_FUNC_ALWAYS;
	SceGxmStencilOp stencilOps[3] = {}; // the stencil test fails, the depth's, none
	bool twoSided = false; // what turns the other way has its own
	struct { SceGxmDepthFunc func; int dwrite; bool noColor; SceGxmStencilFunc stencilFunc; SceGxmStencilOp ops[3]; } back = {};
	bool noColor, vertexReady, fragmentReady;
	unsigned x0, y0, x1, y1;
	float vx, sx, vy, sy;
} g;
static SceGxmColorSurface g_color;
enum : int { SCE_GXM_ERROR_NULL_PROGRAM = static_cast<int>(0x805B0008), SCE_GXM_ERROR_UNIFORM_BUFFER_NOT_RESERVED = static_cast<int>(0x805B0011) };
static volatile unsigned g_fence[16];
static SceGxmNotification* g_pending = nullptr;
static void Catch() { for(int i = 0; i < 2 && g_pending; i++) if(g_pending[i].address) *g_pending[i].address = g_pending[i].value, g_pending[i].address = nullptr; }

// SM2_PIXELS=1: what the pixels of each scene are, for the GPU's time (covered by a triangle; drawn: past the tests), in thousands
struct PIXELS { std::atomic<uint32_t> covered{0}, drawn{0}; };
struct PIXELKIND { unsigned key; bool noColor, dwrite; int func; unsigned mask, tw, th; };
static bool operator<(const PIXELKIND& a, const PIXELKIND& b)
{
	auto t = [](const PIXELKIND& k) { return std::make_tuple(k.key, k.noColor, k.dwrite, k.func, k.mask, k.tw, k.th); };
	return t(a) < t(b);
}
static const bool g_countPixels = getenv("SM2_PIXELS") != nullptr;
static std::map<PIXELKIND, std::array<uint64_t, 3>> g_pixels; // covered, drawn, draws
static std::atomic<uint32_t> g_covered, g_drawn;
static void ShowPixels()
{
	static unsigned scene = 0;
	uint64_t c = 0, d = 0;
	for(auto& k : g_pixels) c += k.second[0], d += k.second[1];
	fprintf(stderr, "[PIXELS] scene %u target %p %ux%u covered %.1f drawn %.1f K\n", ++scene, (const void*)g_color.data, g_color.w, g_color.h, c / 1e3, d / 1e3);
	for(auto& k : g_pixels)
		if(k.second[0] >= 1000) fprintf(stderr, "[PIXELS]    key %05X %s%s func %d mask %X tex %ux%u: covered %.1f drawn %.1f K in %llu draws\n", k.first.key, k.first.noColor ? "DEPTH ONLY " : "", k.first.dwrite ? "writes z" : "no z write", k.first.func, k.first.mask, k.first.tw, k.first.th, k.second[0] / 1e3, k.second[1] / 1e3, (unsigned long long)k.second[2]);
	g_pixels.clear();
}
int sceGxmBeginScene(SceGxmContext*, unsigned, const SceGxmRenderTarget* rt, const void*, SceGxmSyncObject*, SceGxmSyncObject*, const SceGxmColorSurface* c, const SceGxmDepthStencilSurface* d)
{
	assert(!g.open && rt->w == c->w && rt->h == c->h);
	static SceGxmDepthStencilSurface depth;
	g_color = *c, depth = *d;
	g.color = &g_color, g.depth = &depth, g.open = true;
	return 0;
}
int sceGxmEndScene(SceGxmContext*, const SceGxmNotification*, const SceGxmNotification* f)
{
	assert(g.open);
	if(g_countPixels) ShowPixels();
	g.open = false;
	static volatile unsigned* images = nullptr; // where the last scene of each image is told: the first place of the region
	if(f && (!images || f->address < images)) images = f->address;
	if(f && f->address != images) *f->address = f->value;
	else if(f)
	{
		static SceGxmNotification late[2];
		if(late[0].address) *late[0].address = late[0].value;
		late[0] = late[1], late[1] = *f;
		g_pending = late;
	}
	return 0;
}
int sceGxmColorSurfaceInit(SceGxmColorSurface* s, SceGxmColorFormat, int, int, int, unsigned w, unsigned h, unsigned stride, void* data)
{
	assert(!(stride & 1) && !(reinterpret_cast<uintptr_t>(data) & 3));
	*s = {w, h, stride, static_cast<uint32_t*>(data)};
	return 0;
}
int sceGxmCreateRenderTarget(const SceGxmRenderTargetParams* p, SceGxmRenderTarget** rt) { *rt = new SceGxmRenderTarget{p->width, p->height}; return 0; }
int sceGxmDepthStencilSurfaceInit(SceGxmDepthStencilSurface* s, int, int, unsigned stride, void* d, void* stencil) { assert(!(stride & 31)); *s = {stride, static_cast<float*>(d), static_cast<uint8_t*>(stencil)}; return 0; }
int sceGxmDepthStencilSurfaceInitDisabled(SceGxmDepthStencilSurface* s) { *s = {}; return 0; }
void sceGxmDepthStencilSurfaceSetForceLoadMode(SceGxmDepthStencilSurface*, int) {}
void sceGxmDepthStencilSurfaceSetForceStoreMode(SceGxmDepthStencilSurface*, int) {}
// SM2_PICTURES=file: a mark for every picture, to compare two runs whatever the moment of the shots
void MarkPicture(const uint32_t* p)
{
	static FILE* pictures = getenv("SM2_PICTURES") ? fopen(getenv("SM2_PICTURES"), "w") : nullptr;
	if(pictures)
	{
		uint64_t h = 1469598103934665603ull;
		for(size_t i = 0; i + 1 < 960 * 544; i += 2) h = (h ^ (p[i] | static_cast<uint64_t>(p[i + 1]) << 32)) * 1099511628211ull, h ^= h >> 29;
		fprintf(pictures, "%016llx\n", static_cast<unsigned long long>(h)), fflush(pictures);
		static int number = 0; //SM2_PICTURE=n: that one also goes to <SM2_PICTURES>.raw
		static const bool all = getenv("SM2_PICTURE") && !strcmp(getenv("SM2_PICTURE"), "all"); //all: each one to <SM2_PICTURES>.<n>.raw
		static const int wanted = getenv("SM2_PICTURE") && !all ? atoi(getenv("SM2_PICTURE")) : -1;
		const int now = number++;
		if(all || now == wanted)
		{
			FILE* raw = fopen((std::string(getenv("SM2_PICTURES")) + (all ? "." + std::to_string(now) : "") + ".raw").c_str(), "wb");
			fwrite(p, 4, 960 * 544, raw), fclose(raw);
		}
	}
}
int sceGxmDisplayQueueAddEntry(SceGxmSyncObject*, SceGxmSyncObject*, const void* data)
{
	std::lock_guard<std::mutex> lock(g_screenMutex);
	auto p = *static_cast<uint32_t* const*>(data);
	g_screen.assign(p, p + 960 * 544);
	MarkPicture(p);
	return 0;
}
int sceGxmDisplayQueueFinish() { return 0; }
void sceGxmFinish(SceGxmContext*) { assert(!g.open); Catch(); }
volatile unsigned* sceGxmGetNotificationRegion() { return g_fence; }
int sceGxmNotificationWait(const SceGxmNotification* n) { if(*n->address < n->value) Catch(); assert(*n->address >= n->value); return 0; }
int sceGxmPadHeartbeat(const SceGxmColorSurface*, SceGxmSyncObject*) { return 0; }
const SceGxmProgramParameter* sceGxmProgramFindParameterByName(const SceGxmProgram*, const char* n)
{
	for(int i = 0; i < 25; i++)
		if(!strcmp(n, g_names[i])) { g_params[i].slot = i; return &g_params[i]; }
	return nullptr;
}
unsigned sceGxmProgramGetDefaultUniformBufferSize(const SceGxmProgram*) { return 64; }
unsigned sceGxmProgramParameterGetResourceIndex(const SceGxmProgramParameter* p) { return p->slot; }
// the console refuses a draw whose uniforms were not reserved after its programs were set
void* FakeUniforms(bool fragment) { return fragment ? g_fu : g_vu; }
int sceGxmReserveFragmentDefaultUniformBuffer(SceGxmContext*, void** p) { if(!g.fp) return SCE_GXM_ERROR_NULL_PROGRAM; g.fragmentReady = true; *p = g_fu; return 0; }
int sceGxmReserveVertexDefaultUniformBuffer(SceGxmContext*, void** p) { if(!g.vp) return SCE_GXM_ERROR_NULL_PROGRAM; g.vertexReady = true; *p = g_vu; return 0; }
void sceGxmSetCullMode(SceGxmContext*, int) {}
void sceGxmSetDefaultRegionClipAndViewport(SceGxmContext*, unsigned x, unsigned y)
{
	g.x0 = g.y0 = 0, g.x1 = x, g.y1 = y;
	g.vx = g.sx = (x + 1) * 0.5f, g.vy = (y + 1) * 0.5f, g.sy = -g.vy;
}
void sceGxmSetFragmentProgram(SceGxmContext*, const SceGxmFragmentProgram* p) { g.fp = p, g.fragmentReady = false; }
void sceGxmSetFrontFragmentProgramEnable(SceGxmContext*, int e) { g.noColor = !e; }
int sceGxmSetFragmentTexture(SceGxmContext*, unsigned, const SceGxmTexture* t) { g.tex = *t; return 0; }
void sceGxmSetFrontDepthFunc(SceGxmContext*, SceGxmDepthFunc f) { g.func = f; }
void sceGxmSetFrontDepthWriteEnable(SceGxmContext*, int e) { g.dwrite = e; }
void sceGxmSetFrontStencilRef(SceGxmContext*, unsigned r) { g.stencilRef = r; }
void sceGxmSetFrontStencilFunc(SceGxmContext*, SceGxmStencilFunc f, SceGxmStencilOp a, SceGxmStencilOp b, SceGxmStencilOp c, unsigned char compare, unsigned char write) { assert(compare == 255 && write == 255); g.stencilFunc = f, g.stencilOps[0] = a, g.stencilOps[1] = b, g.stencilOps[2] = c; }
void sceGxmSetTwoSidedEnable(SceGxmContext*, SceGxmTwoSidedMode m) { g.twoSided = m == SCE_GXM_TWO_SIDED_ENABLED; }
void sceGxmSetBackDepthFunc(SceGxmContext*, SceGxmDepthFunc f) { g.back.func = f; }
void sceGxmSetBackDepthWriteEnable(SceGxmContext*, int e) { g.back.dwrite = e; }
void sceGxmSetBackFragmentProgramEnable(SceGxmContext*, int e) { g.back.noColor = !e; }
void sceGxmSetBackStencilFunc(SceGxmContext*, SceGxmStencilFunc f, SceGxmStencilOp a, SceGxmStencilOp b, SceGxmStencilOp c, unsigned char compare, unsigned char write) { assert(compare == 255 && write == 255); g.back.stencilFunc = f, g.back.ops[0] = a, g.back.ops[1] = b, g.back.ops[2] = c; }
void sceGxmSetRegionClip(SceGxmContext*, int, unsigned a, unsigned b, unsigned c, unsigned d) { g.x0 = a & ~31u, g.y0 = b & ~31u, g.x1 = c | 31, g.y1 = d | 31; }
int sceGxmSetUniformDataF(void* b, const SceGxmProgramParameter* p, unsigned, unsigned n, const float* v) { memcpy(static_cast<float(*)[4]>(b)[p->slot], v, n * 4); return 0; }
void sceGxmSetVertexProgram(SceGxmContext*, const SceGxmVertexProgram* p) { g.vp = p, g.vertexReady = false; }
int sceGxmSetVertexUniformBuffer(SceGxmContext*, unsigned n, const void* p) { assert(n == 0); g.bones = static_cast<const float (*)[4]>(p); return 0; }
int sceGxmSetVertexStream(SceGxmContext*, unsigned n, const void* p) { g.streams[n] = static_cast<const uint8_t*>(p); return 0; }
void sceGxmSetViewport(SceGxmContext*, float a, float b, float c, float d, float, float) { g.vx = a, g.sx = b, g.vy = c, g.sy = d; }
int sceGxmShaderPatcherCreateFragmentProgram(SceGxmShaderPatcher*, SceGxmShaderPatcherId id, int, int, const SceGxmBlendInfo* b, const SceGxmProgram*, SceGxmFragmentProgram** out)
{
	*out = new SceGxmFragmentProgram{id, b ? b->colorMask : 15u};
	if(b) (*out)->func = b->colorFunc, (*out)->src = b->colorSrc, (*out)->dst = b->colorDst;
	return 0;
}
int sceGxmShaderPatcherCreateVertexProgram(SceGxmShaderPatcher*, SceGxmShaderPatcherId id, const SceGxmVertexAttribute* a, unsigned, const SceGxmVertexStream*, unsigned, SceGxmVertexProgram** out) { *out = new SceGxmVertexProgram{id, id && id->kind == 9 ? 8 : id && id->kind == 8 ? 7 : id && id->kind == 7 ? 6 : id && id->kind == 6 ? 5 : id && id->kind == 5 ? 4 : id && id->kind == 4 ? (a->format == SCE_GXM_ATTRIBUTE_FORMAT_U16 ? 3 : 2) : a && a->format == SCE_GXM_ATTRIBUTE_FORMAT_U16}; return 0; }
int sceGxmSyncObjectCreate(SceGxmSyncObject** s) { *s = new SceGxmSyncObject{}; return 0; }
int sceGxmTextureInitLinear(SceGxmTexture* t, const void* data, int format, unsigned w, unsigned h, unsigned)
{
	assert(!(reinterpret_cast<uintptr_t>(data) & 15));
	*t = {data, format, w, h, 0, 0, 0, 0, nullptr};
	return 0;
}
int sceGxmTextureInitTiled(SceGxmTexture* t, const void* data, int format, unsigned w, unsigned h, unsigned) { assert(format == SCE_GXM_TEXTURE_FORMAT_F32_R && !(w & 31)); *t = {data, format, w, h, 0, 0, 0, 0, nullptr}; return 0; }
int sceGxmTextureSetMagFilter(SceGxmTexture* t, int f) { t->mag = f; return 0; }
int sceGxmTextureSetMinFilter(SceGxmTexture* t, int f) { t->min = f; return 0; }
int sceGxmTextureSetPalette(SceGxmTexture* t, const void* p) { assert(!(reinterpret_cast<uintptr_t>(p) & 63)); t->palette = static_cast<const uint32_t*>(p); return 0; }
int sceGxmTextureSetUAddrMode(SceGxmTexture* t, int m) { t->u = m; return 0; }
int sceGxmTextureSetHeight(SceGxmTexture* t, unsigned h) { t->h = h; return 0; }
int sceGxmTextureSetVAddrMode(SceGxmTexture* t, int m) { t->v = m; return 0; }

struct V4 { float c[4]; };
static inline float sat(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static inline V4 unpack(uint32_t p) { return {{(p & 255) / 255.0f, (p >> 8 & 255) / 255.0f, (p >> 16 & 255) / 255.0f, (p >> 24) / 255.0f}}; }
static uint32_t Texel(int x, int y)
{
	auto& t = g.tex;
	int w = t.w, h = t.h;
	x = t.u == SCE_GXM_TEXTURE_ADDR_REPEAT ? ((x % w) + w) % w : std::clamp(x, 0, w - 1);
	y = t.v == SCE_GXM_TEXTURE_ADDR_REPEAT ? ((y % h) + h) % h : std::clamp(y, 0, h - 1);
	unsigned stride = (t.w + 7) & ~7u;
	if(t.format == SCE_GXM_TEXTURE_FORMAT_P8_ABGR) return t.palette[static_cast<const uint8_t*>(t.data)[y * stride + x]];
	return static_cast<const uint32_t*>(t.data)[y * stride + x];
}
static V4 Sample(float u, float v)
{
	if(!(std::fabs(u) < 1e6f) || !(std::fabs(v) < 1e6f)) u = v = 0;
	u *= g.tex.w, v *= g.tex.h;
	if(g.tex.mag != SCE_GXM_TEXTURE_FILTER_LINEAR) return unpack(Texel(std::floor(u), std::floor(v)));
	u -= 0.5f, v -= 0.5f;
	int x = std::floor(u), y = std::floor(v);
	float fx = u - x, fy = v - y;
	V4 a = unpack(Texel(x, y)), b = unpack(Texel(x + 1, y)), c = unpack(Texel(x, y + 1)), d = unpack(Texel(x + 1, y + 1)), r;
	for(int i = 0; i < 4; i++) r.c[i] = (a.c[i] * (1 - fx) + b.c[i] * fx) * (1 - fy) + (c.c[i] * (1 - fx) + d.c[i] * fx) * fy;
	return r;
}

// The programs of the shadows (SHADOW_* in gs_shaders.h), with the stencil. Triangles as GXM draws them, computed in double precision
static void DrawShadowBand(const void* indices, unsigned count, int bandY0, int bandY1)
{
	struct In { float x, y, z; uint32_t color; float s, t, q; uint32_t fog; };
	auto idx = static_cast<const uint16_t*>(indices);
	const int program = g.fp->program->kind, vertices = g.vp->program->kind;
	assert(vertices == 2 || (vertices >= 13 && g.noColor));
	// VOLUME_VERTEX: the tests are the same on both sides, nothing is drawn, only what it does to the stencil is not
	assert(g.twoSided == (vertices == 15) && (!g.twoSided || (g.back.noColor && !g.dwrite && !g.back.dwrite && g.func == g.back.func && g.stencilFunc == SCE_GXM_STENCIL_FUNC_ALWAYS && g.back.stencilFunc == SCE_GXM_STENCIL_FUNC_ALWAYS)));
	for(unsigned i = 0; i < count; i += 3)
	{
		In v[3];
		double X[3], Y[3], Z[3];
		bool other = false;
		for(int j = 0; j < 3; j++)
		{
			if(vertices == 15)
			{
				struct { uint16_t x, y; float z; } from;
				memcpy(&from, g.streams[0] + idx[i + j] * sizeof(from), sizeof(from));
				X[j] = from.x * 0.00048828125 - g_vu[14][0], Y[j] = g_vu[14][1] - from.y * 0.00048828125, Z[j] = from.z / 4294967296.0;
			}
			else memcpy(&v[j], g.streams[0] + idx[i + j] * sizeof(In), sizeof(In));
			if(vertices == 15) ;
			else if(vertices == 2) X[j] = v[j].x, Y[j] = v[j].y, Z[j] = 0.5;
			else X[j] = v[j].x * 0.0078125 - 0.998046875, Y[j] = 0.998046875 - v[j].y * 0.0078125, Z[j] = v[j].z / 4294967296.0;
			if((vertices == 13 || vertices == 14) && ((v[j].color & 255) / 255.0f < 0.5f) != (vertices == 13)) other = true;
			assert(Z[j] >= 0 && Z[j] <= 1); // GXM would cut it
			X[j] = X[j] * g.sx + g.vx, Y[j] = Y[j] * g.sy + g.vy;
		}
		if(other) continue;
		const double area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
		if(area == 0 || !std::isfinite(area)) continue;
		const int x0 = std::max<double>(g.x0, std::floor(std::min({X[0], X[1], X[2]}))), x1 = std::min<double>(std::min(g.x1, g.color->w - 1), std::ceil(std::max({X[0], X[1], X[2]})));
		const int y0 = std::max<double>(std::max<int>(g.y0, bandY0), std::floor(std::min({Y[0], Y[1], Y[2]}))), y1 = std::min<double>(std::min<int>(std::min(g.y1, g.color->h - 1), bandY1), std::ceil(std::max({Y[0], Y[1], Y[2]})));
		const double s = area > 0 ? 1 : -1;
		static const bool turned = getenv("SM2_TURNED") != nullptr; // which way the front is
		const auto& ops = g.twoSided && (area < 0) != turned ? g.back.ops : g.stencilOps;
		auto edge = [&](int a, int b, double px, double py) {
			const double e = ((X[b] - X[a]) * (py - Y[a]) - (Y[b] - Y[a]) * (px - X[a])) * s;
			if(e != 0) return e > 0;
			const double dx = (X[b] - X[a]) * s, dy = (Y[b] - Y[a]) * s;
			return dy < 0 || (dy == 0 && dx > 0);
		};
		for(int y = y0; y <= y1; y++)
			for(int x = x0; x <= x1; x++)
			{
				const double px = x + 0.5, py = y + 0.5;
				if(!edge(0, 1, px, py) || !edge(1, 2, px, py) || !edge(2, 0, px, py)) continue;
				const double w1 = ((px - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (py - Y[0])) / area, w2 = ((X[1] - X[0]) * (py - Y[0]) - (px - X[0]) * (Y[1] - Y[0])) / area, w0 = 1 - w1 - w2;
				float z = Z[0] * w0 + Z[1] * w1 + Z[2] * w2;
				const float tu = v[0].s * w0 + v[1].s * w1 + v[2].s * w2, tv = v[0].t * w0 + v[1].t * w1 + v[2].t * w2;
				if(program == 10)
				{
					assert(g.tex.format == SCE_GXM_TEXTURE_FORMAT_F32_R && g.tex.mag == SCE_GXM_TEXTURE_FILTER_POINT);
					const int u = std::clamp<int>(std::floor(tu * g.tex.w), 0, g.tex.w - 1), w = std::clamp<int>(std::floor(tv * g.tex.h), 0, g.tex.h - 1);
					z = std::max((0.999999940395355224609375f - static_cast<const float*>(g.tex.data)[w * g.tex.w + u]) * 0.00390625f, 0.0f);
				}
				float* d = g.depth->data ? g.depth->data + y * g.depth->stride + x : nullptr;
				uint8_t* stencil = g.depth->stencil ? g.depth->stencil + y * g.depth->stride + x : nullptr;
				const bool out = stencil && g.stencilFunc == SCE_GXM_STENCIL_FUNC_NOT_EQUAL && *stencil == g.stencilRef;
				const bool behind = d && g.func != SCE_GXM_DEPTH_FUNC_ALWAYS && !(g.func == SCE_GXM_DEPTH_FUNC_GREATER_EQUAL ? z >= *d : z > *d);
				if(stencil)
					switch(ops[out ? 0 : behind ? 1 : 2])
					{
					case SCE_GXM_STENCIL_OP_KEEP: break;
					case SCE_GXM_STENCIL_OP_ZERO: *stencil = 0; break;
					case SCE_GXM_STENCIL_OP_INCR_WRAP: ++*stencil; break;
					case SCE_GXM_STENCIL_OP_DECR_WRAP: --*stencil; break;
					}
				if(out || behind) continue;
				if(d && g.dwrite) *d = z;
				if(g.noColor) continue;
				uint32_t a = 0;
				if(program == 11) a = 128;
				if(program == 12)
				{
					const float k = 0.000625f, l = 0.00607421875f;
					a = static_cast<uint32_t>((Sample(tu + k, tv + k).c[3] * 0.018225f + (Sample(tu + l, tv + k).c[3] + Sample(tu + k, tv + l).c[3]) * 0.116775f + Sample(tu + l, tv + l).c[3] * 0.748225f) * 255 + 0.5f);
				}
				g.color->data[y * g.color->stride + x] = a * 0x01010101u;
			}
	}
}

// SM2_SHADOWCHECK=1: the same passes as the GS does them, in whole numbers, from the depths and the triangles alone; then the
// two pictures are compared. SM2_SHADOWCHECK=2: with a fault on purpose (a limit at 255 instead of a return to 0).
static void CheckShadows(const void* indices, unsigned count)
{
	static const int mode = getenv("SM2_SHADOWCHECK") ? atoi(getenv("SM2_SHADOWCHECK")) : 0;
	if(!mode) return;
	constexpr int N = 256;
	static uint32_t depths[N * N];
	static uint8_t counts[N * N];
	static unsigned pictures = 0, triangles = 0;
	const int program = g.fp->program->kind, vertices = g.vp->program->kind;
	if(program == 10)
	{
		auto from = static_cast<const float*>(g.tex.data);
		for(int y = 0; y < N; y++)
			for(int x = 0; x < N; x++) depths[y * N + x] = 0xFFFFFF - static_cast<uint32_t>(std::min<int64_t>(std::llround(from[y * 2 * g.tex.w + x * 2] * 16777216.0), 0xFFFFFF)) /* the GS has a limit */;
		memset(counts, 0, sizeof(counts)), triangles = 0;
	}
	if(vertices == 13 || vertices == 15) // both kinds of faces are in the list
	{
		auto idx = static_cast<const uint16_t*>(indices);
		for(unsigned i = 0; i < count; i += 3, triangles++)
		{
			// 12.4 coordinates, everything times 64 to have the quarter of a pixel
			struct { float x, y, z; uint32_t color; float rest[4]; } v[3];
			int64_t X[3], Y[3], Z[3];
			if(vertices == 15) for(int j = 0; j < 3; j++) // which way it turns says what it adds
			{
				struct { uint16_t x, y; float z; } from;
				memcpy(&from, g.streams[0] + idx[i + j] * sizeof(from), sizeof(from));
				v[j] = {static_cast<float>(from.x / 16.0 - (g_vu[14][0] - 0.998046875) * 128), static_cast<float>(from.y / 16.0 - (g_vu[14][1] - 0.998046875) * 128), from.z, 0};
				if(j == 2) v[0].color = v[1].color = v[2].color = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y) > 0 ? 1 : 0xFFFFFF;
			}
			else for(int j = 0; j < 3; j++) memcpy(&v[j], g.streams[0] + idx[i + j] * 32, 32);
			for(int j = 0; j < 3; j++) X[j] = std::llround(v[j].x * 16.0) * 4, Y[j] = std::llround(v[j].y * 16.0) * 4, Z[j] = std::llround(static_cast<double>(v[j].z));
			static FILE* dump = getenv("SM2_SHADOWDUMP") ? fopen(getenv("SM2_SHADOWDUMP"), "w") : nullptr; // the triangles of the first picture
			if(dump && !pictures) fprintf(dump, "%02X %g %g %.0f  %g %g %.0f  %g %g %.0f\n", v[2].color & 255, v[0].x, v[0].y, v[0].z, v[1].x, v[1].y, v[1].z, v[2].x, v[2].y, v[2].z), fflush(dump);
			int64_t area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
			if(!area) continue;
			if(area < 0) std::swap(X[1], X[2]), std::swap(Y[1], Y[2]), std::swap(Z[1], Z[2]), area = -area;
			const uint32_t add = v[2].color & 255;
			if((add != 1 && add != 255) || ((v[0].color ^ v[2].color) | (v[1].color ^ v[2].color)) & 0xFFFFFF) fprintf(stderr, "[SHADOWS] colours %08X %08X %08X\n", v[0].color, v[1].color, v[2].color);
			const int y0 = std::max<int64_t>(0, std::min({Y[0], Y[1], Y[2]}) / 64 - 1), y1 = std::min<int64_t>(N - 1, std::max({Y[0], Y[1], Y[2]}) / 64 + 1);
			const int x0 = std::max<int64_t>(0, std::min({X[0], X[1], X[2]}) / 64 - 1), x1 = std::min<int64_t>(N - 1, std::max({X[0], X[1], X[2]}) / 64 + 1);
			for(int y = y0; y <= y1; y++)
				for(int x = x0; x <= x1; x++)
				{
					const int64_t px = x * 64 + 16, py = y * 64 + 16;
					int64_t w[3];
					bool inside = true;
					for(int e = 0; e < 3 && inside; e++)
					{
						const int a = (e + 1) % 3, b = (e + 2) % 3;
						const int64_t dx = X[b] - X[a], dy = Y[b] - Y[a];
						w[e] = dx * (py - Y[a]) - dy * (px - X[a]);
						inside = w[e] > 0 || (!w[e] && (dy < 0 || (!dy && dx > 0)));
					}
					if(!inside) continue;
					const auto z = static_cast<int64_t>((static_cast<__int128>(w[0]) * Z[0] + static_cast<__int128>(w[1]) * Z[1] + static_cast<__int128>(w[2]) * Z[2]) / area);
					if(std::min<int64_t>(z, 0xFFFFFF) < depths[y * N + x]) continue;
					uint8_t& c = counts[y * N + x];
					c = mode == 2 ? std::min<uint32_t>(c + add, 255) : c + add;
				}
		}
	}
	if(program == 12) // the picture is finished
	{
		static uint8_t now[N * N], next[N * N];
		if(getenv("SM2_SHADOWSHOW"))
		{
			int shown = 0, lo[2] = {N, N}, hi[2] = {};
			for(int i = 0; i < N * N; i++)
				if((static_cast<const uint32_t*>(g.tex.data)[i] >> 31) != !!counts[i])
				{
					lo[0] = std::min(lo[0], i % N), hi[0] = std::max(hi[0], i % N), lo[1] = std::min(lo[1], i / N), hi[1] = std::max(hi[1], i / N);
					if(shown++ % 500 == 0) fprintf(stderr, "[SHADOWS] at %d,%d: count %d, depth %u, picture %08X\n", i % N, i / N, counts[i], depths[i], static_cast<const uint32_t*>(g.tex.data)[i]);
				}
			if(shown) fprintf(stderr, "[SHADOWS] the pixels apart: %d,%d to %d,%d\n", lo[0], lo[1], hi[0], hi[1]);
		}
		int full = 0, mask[2] = {};
		for(int i = 0; i < N * N; i++) now[i] = counts[i] ? 0x80 : 0, full += !!counts[i], mask[(static_cast<const uint32_t*>(g.tex.data)[i] >> 24) != now[i]]++;
		for(int pass = 0; pass < 4; pass++)
		{
			// S and T as the game gives them for each strip of 32 pixels, a filter with fractions of 4 bits
			const double su = pass & 1 ? 0.5 : 1.5333, sv = pass & 1 ? 1.5333 : 0.5, step = 0.99975;
			for(int y = 0; y < N; y++)
				for(int x = 0; x < N; x++)
				{
					const int u = static_cast<int>(std::floor((su + x * step) * 16)) - 8, w = static_cast<int>(std::floor((sv + y * step) * 16)) - 8;
					auto at = [&](int a, int b) { return static_cast<int>(now[std::clamp(b, 0, N - 1) * N + std::clamp(a, 0, N - 1)]); };
					const int fu = u & 15, fv = w & 15, a = u >> 4, b = w >> 4;
					const int cs = ((at(a, b) * (16 - fu) + at(a + 1, b) * fu) * (16 - fv) + (at(a, b + 1) * (16 - fu) + at(a + 1, b + 1) * fu) * fv) >> 8;
					next[y * N + x] = (((now[y * N + x] - cs) * 0x20) >> 7) + cs;
				}
			memcpy(now, next, sizeof(now));
		}
		int apart[5] = {}, most = 0; // 0, 1 or 2, up to 8, up to 32, more
		for(int i = 0; i < N * N; i++)
		{
			const int d = std::abs(static_cast<int>(g.color->data[i] >> 24) - now[i]);
			apart[d == 0 ? 0 : d <= 2 ? 1 : d <= 8 ? 2 : d <= 32 ? 3 : 4]++, most = std::max(most, d);
		}
		fprintf(stderr, "[SHADOWS] picture %u: %u triangles, %.1f %% in the shadow; before the softening %d pixels apart; after: %d the same, %d by 1 or 2, %d by 8 at most, %d by 32 at most, %d more (%d at most)\n",
			++pictures, triangles, full * 100.0 / (N * N), mask[1], apart[0], apart[1], apart[2], apart[3], apart[4], most);
	}
}

static void DrawBand(const void* indices, unsigned count, int bandY0, int bandY1);
int sceGxmDraw(SceGxmContext*, int, int, const void* indices, unsigned count)
{
	static bool skip = getenv("SM2_NODRAW") != nullptr; // only the speed matters
	if(skip) return 0;
	assert(g.open && count % 3 == 0);
	const bool shadows = g.fp->program->kind >= 10 && g.fp->program->kind != 16;
	if(g.vp->program->kind == 15 && !g.vertexReady) return SCE_GXM_ERROR_UNIFORM_BUFFER_NOT_RESERVED;
	if(g.fp->program->kind != 3 && !shadows && (!g.vertexReady || !g.fragmentReady)) return SCE_GXM_ERROR_UNIFORM_BUFFER_NOT_RESERVED;
	// bands of lines in parallel, each in primitive order
	const int bands = 16, rows = (g.color->h + bands - 1) / bands;
	auto band = [&](size_t b) {
		if(shadows) DrawShadowBand(indices, count, b * rows, (b + 1) * rows - 1);
		else DrawBand(indices, count, b * rows, (b + 1) * rows - 1);
	};
#ifdef __APPLE__
	auto* all = &band;
	dispatch_apply(bands, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^(size_t b) { (*all)(b); });
#else
	std::vector<std::thread> threads;
	for(int b = 0; b < bands; b++) threads.emplace_back(band, b);
	for(auto& t : threads) t.join();
#endif
	if(shadows) return CheckShadows(indices, count), 0;
	if(g_countPixels)
	{
		const bool present = g.fp->program->kind == 3;
		auto& n = g_pixels[{present ? 0xFFFFFu : g.fp->program->key, g.noColor, g.dwrite != 0, static_cast<int>(g.func), g.fp->mask, g.tex.w, g.tex.h}];
		n[0] += g_covered.exchange(0), n[1] += g_drawn.exchange(0), n[2]++;
	}
	return 0;
}
int sceGxmDrawInstanced(SceGxmContext* c, int primitive, int format, const void* indices, unsigned count, unsigned wrap)
{
	assert(g.vp->strips == 5 && wrap && count % wrap == 0);
	g.wrap = wrap;
	const int r = sceGxmDraw(c, primitive, format, indices, count);
	g.wrap = 0;
	return r;
}
static void DrawBand(const void* indices, unsigned count, int bandY0, int bandY1)
{
	struct In { float x, y, z; uint32_t color; float s, t, q; uint32_t fog; };
	auto idx = static_cast<const uint16_t*>(indices);
	bool present = g.fp->program->kind == 3;
	unsigned key = g.fp->program->key;
	const bool smoke = g.fp->program->kind == 16; // GS_SMOKE_FS: 10c09 with its constants inside, and the source times its alpha done by GXM
	GS_FS_KEY k = {};
	k.tex = key & 1, k.function = key >> 1 & 3, k.texAlpha = key >> 3 & 1, k.rgb24 = key >> 4 & 1, k.clampS = key >> 5 & 3, k.clampT = key >> 7 & 3;
	k.fog = key >> 9 & 1, k.blend = key >> 10 & 1, k.atst = key >> 11 & 7, k.atstInverse = key >> 14 & 1, k.scissor = key >> 15 & 1, k.fixed = key >> 16 & 1;
	enum { SCALE, DEPTH, TEXSIZE, CLAMP, MISC, FOG, BAB, BCD, SCISSOR, MASK, PLACE = 14, FOGS, MESH = 19 };
	struct Strip { float s, t, q; uint32_t color; uint16_t x, xh, y, yh, z[2]; uint32_t w; }; // GPU_VERTEX
	const float(*u)[4] = g_fu;
	const float R = 1.9921875f;
	uint32_t covered = 0, drawn = 0;
	for(unsigned i = 0; i < count; i += 3)
	{
		In v[3];
		float X[3], Y[3], Z[3];
		for(int j = 0; j < 3; j++)
		{
			if(g.vp->strips == 5)
			{
				// GS_BOX_VS, line by line
				if(!g.wrap) abort();
				struct { float base[2]; uint16_t size[4]; uint8_t tex[4]; } box;
				struct { int8_t corner[4], pick[4], normal[4]; } at;
				int8_t turn[4];
				memcpy(turn, g.streams[2] + i / g.wrap * 4, 4), memcpy(&box, g.streams[1] + i / g.wrap * 20, 20), memcpy(&at, g.streams[0] + idx[i % g.wrap + j] * 12, 12); // the console reads the same indices again for each instance
				const float(*K)[4] = g_vu + MESH;
				const float s = box.size[2] * K[0][0] - 1, c = box.size[3] * K[0][0] - 1;
				const float tx = at.normal[0] * turn[0], ty = at.normal[1] * turn[1];
				const float wx = (at.corner[0] + tx) * static_cast<float>(box.tex[0]) * 0.5f, wy = (at.corner[1] + ty) * static_cast<float>(box.tex[1]) * 0.5f;
				const float p[3] = {box.base[0] + wx * c - wy * s, box.size[0] + at.corner[2] * static_cast<float>(box.size[1]), box.base[1] + wx * s + wy * c};
				float cl[4], L[4], rgba[4];
				for(int a = 0; a < 4; a++) cl[a] = (K[2][a] * p[0] + K[3][a] * p[1] + K[4][a] * p[2] + K[5][a]) * turn[3] + (a == 3) * (1 - turn[3]);
				const float q = 1 / cl[3], nx = tx * c - ty * s, nz = tx * s + ty * c;
				for(int a = 0; a < 4; a++) L[a] = std::max(K[6][a] * nx + K[7][a] * nz, 0.0f);
				const float ax = K[14][0] - box.base[0], ay = K[14][1] - box.size[0], az = K[14][2] - box.base[1];
				const float fog = std::min(std::max((std::sqrt(std::fabs(ax * ax + ay * ay + K[14][3] * az * az)) - K[15][0]) * K[15][1], 0.0f), K[15][2]) * std::max(tx, 0.0f);
				const float side = 1 - at.corner[3];
				uint32_t color = 0;
				for(int a = 0; a < 3; a++)
				{
					float v = K[8][a] + K[9][a] * std::min(p[1], K[8][3]) + K[10][a] * L[0] + K[11][a] * L[1] + K[12][a] * L[2] + K[13][a] * L[3];
					v += (K[16][a] - v) * fog;
					rgba[a] = std::floor(std::min(std::max(v, 0.0f), 255.0f));
				}
				rgba[3] = K[9][3];
				for(int a = 0; a < 4; a++) color |= static_cast<uint32_t>(rgba[a] * side + K[17][a] * at.corner[3]) << a * 8;
				float S = 0;
				for(int a = 0; a < 4; a++) S += at.pick[a] * static_cast<float>(box.tex[a]) * K[1][a];
				v[j] = {std::floor(cl[0] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][1], std::floor(cl[1] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][2], std::floor(cl[2] * q * (K[0][3] + turn[2] * K[15][3])), color,
				        S * q, (K[0][1] + at.corner[2] * static_cast<float>(box.size[1]) * K[0][2]) * side * q, q, static_cast<uint32_t>(g_vu[FOGS][1] * 255 + 0.5f)};
			}
			else if(g.vp->strips >= 7)
			{
				// GS_BUILDING_VS and GS_MIRROR_VS, line by line
				struct { float p[3], st[2]; uint8_t c[4]; } from;
				memcpy(&from, g.streams[0] + idx[i + j] * sizeof(from), sizeof(from));
				const float(*K)[4] = g_vu + MESH;
				if(from.c[0] > 3) abort();
				float cl[4], st[2] = {from.st[0], from.st[1]}, rgba[4], depth = from.c[1] * 0.08f;
				for(int a = 0; a < 4; a++) cl[a] = K[0][a] * from.p[0] + K[1][a] * from.p[1] + K[2][a] * from.p[2] + K[3][a];
				const float q = 1 / cl[3];
				if(g.vp->strips == 7)
				{
					const float* side = K[7 + from.c[0]];
					const float low = std::min(from.p[1], K[4][3]), high = std::min(std::max(from.p[1], K[4][3]), K[5][3]) - K[4][3];
					for(int a = 0; a < 3; a++) rgba[a] = std::floor(std::min(std::max(K[4][a] + K[5][a] * low + K[6][a] * high + side[a], 0.0f), 255.0f));
					rgba[3] = side[3];
					if(from.c[2]) memcpy(rgba, K[11], 16);
				}
				else
				{
					float P[3];
					const float* N = K[8 + from.c[0]];
					for(int a = 0; a < 3; a++) P[a] = K[4][a] * from.p[0] + K[5][a] * from.p[1] + K[6][a] * from.p[2] + K[7][a];
					const float size = 1 / std::sqrt(P[0] * P[0] + P[1] * P[1] + P[2] * P[2]);
					const float twice = (P[0] * N[0] + P[1] * N[1] + P[2] * N[2]) * size * 2;
					for(int a = 0; a < 2; a++) st[a] = (P[a] * size - N[a] * twice) * 0.5f + 0.5f;
					memcpy(rgba, K[12], 16);
					depth = K[4][3];
				}
				uint32_t color = 0;
				for(int a = 0; a < 4; a++) color |= static_cast<uint32_t>(rgba[a]) << a * 8;
				v[j] = {std::floor(cl[0] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][1], std::floor(cl[1] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][2], std::floor(cl[2] * q * depth), color,
				        st[0] * q, st[1] * q, q, static_cast<uint32_t>(g_vu[FOGS][1] * 255 + 0.5f)};
			}
			else if(g.vp->strips == 6)
			{
				// GS_PEOPLE_VS, line by line
				struct { int16_t p[3]; uint8_t ny, nz; int16_t st[2]; uint8_t c[4]; } from;
				memcpy(&from, g.streams[0] + idx[i + j] * sizeof(from), sizeof(from));
				const float(*K)[4] = g_vu + MESH;
				if(from.c[0] > 84) abort();
				const float(*B)[4] = g.bones + from.c[0];
				float P[3], N[3], cl[4], L[4];
				for(int a = 0; a < 3; a++)
				{
					P[a] = B[0][a] * (from.p[0] * K[0][0]) + B[1][a] * (from.p[1] * K[0][0]) + B[2][a] * (from.p[2] * K[0][0]) + B[3][a];
					N[a] = B[0][a] * (from.c[3] * K[0][1] - 1) + B[1][a] * (from.ny * K[0][1] - 1) + B[2][a] * (from.nz * K[0][1] - 1);
				}
				for(int a = 0; a < 4; a++) cl[a] = K[2][a] * P[0] + K[3][a] * P[1] + K[4][a] * P[2] + K[5][a], L[a] = std::max(K[6][a] * N[0] + K[7][a] * N[1] + K[8][a] * N[2], 0.0f);
				uint32_t color = static_cast<uint32_t>(K[1][3]) << 24;
				for(int a = 0; a < 3; a++) color |= static_cast<uint32_t>(std::min(std::max(K[9][a] * L[0] + K[10][a] * L[1] + K[11][a] * L[2] + K[12][a] * L[3] + K[13][a], 0.0f), 255.0f)) << a * 8;
				const float q = 1 / cl[3];
				v[j] = {std::floor(cl[0] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][1], std::floor(cl[1] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][2], std::floor(cl[2] * q * K[0][3]), color,
				        (from.st[0] * K[0][2] + K[1][0]) * q, (from.st[1] * K[0][2] + K[1][1]) * q, q, static_cast<uint32_t>(g_vu[FOGS][1] * 255 + 0.5f)};
			}
			else if(g.vp->strips == 4)
			{
				// GS_SCENE_VS, line by line
				struct { int16_t p[3]; uint8_t ny, nz; int16_t st[2]; uint8_t c[4]; } from;
				memcpy(&from, g.streams[0] + idx[i + j] * sizeof(from), sizeof(from));
				const float(*K)[4] = g_vu + MESH;
				const float px = (from.p[0] + K[15][0]) * K[0][0], py = (from.p[1] + K[15][1]) * K[0][0], pz = (from.p[2] + K[15][2]) * K[0][0];
				float cl[4], v3[3], N3[3];
				for(int a = 0; a < 4; a++) cl[a] = K[2][a] * px + K[3][a] * py + K[4][a] * pz + K[5][a];
				const float q = 1 / cl[3];
				for(int a = 0; a < 3; a++) v3[a] = K[9][a] * px + K[10][a] * py + K[11][a] * pz + K[12][a];
				const float size = 1 / std::sqrt(v3[0] * v3[0] + v3[1] * v3[1] + v3[2] * v3[2]);
				for(float& f : v3) f *= size;
				const float nx = from.c[3] * K[0][2] - 1, ny = from.ny * K[0][2] - 1, nz = from.nz * K[0][2] - 1;
				for(int a = 0; a < 3; a++) N3[a] = K[9][a] * nx + K[10][a] * ny + K[11][a] * nz;
				const float twice = 2 * (v3[0] * N3[0] + v3[1] * N3[1] + v3[2] * N3[2]);
				float st[2];
				for(int a = 0; a < 2; a++) st[a] = from.st[a] * K[0][1] + K[1][a] + K[6][a] * px + K[7][a] * py + K[8][a] * pz + (v3[a] - N3[a] * twice) * K[1][2];
				uint32_t color = 0;
				float up = 0.5f - v3[1] * 0.5f;
				up *= up;
				for(int a = 0; a < 4; a++) color |= static_cast<uint32_t>(std::min(std::floor(std::min(std::max(from.c[a] * K[13][a] + K[16][a] * (up * up), 0.0f), K[1][3])) + K[14][a], 255.0f)) << a * 8;
				v[j] = {std::floor(cl[0] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][1], std::floor(cl[1] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][2], std::floor(cl[2] * q * K[0][3]), color, st[0] * q, st[1] * q, q, static_cast<uint32_t>(g_vu[FOGS][1] * 255 + 0.5f)};
			}
			else if(g.vp->strips >= 2)
			{
				// GS_MESH_VS
				struct { uint16_t p[3]; uint8_t ny, nz; int16_t st[2]; uint8_t c[3], nx; } from;
				memcpy(&from, g.streams[0] + idx[i + j] * sizeof(from), sizeof(from));
				const float(*K)[4] = g_vu + MESH;
				float p[3], cl[4], N[3], L[4], n[3] = {from.nx * K[0][2] - 1, from.ny * K[0][2] - 1, from.nz * K[0][2] - 1};
				for(int a = 0; a < 3; a++) p[a] = (g.vp->strips == 3 ? from.p[a] : static_cast<int16_t>(from.p[a])) * K[0][0];
				float y = p[1] + K[1][2], t0 = std::min(y, K[1][0]), t1 = std::min(std::max(y, K[1][0]), K[1][1]) - K[1][0];
				for(int a = 0; a < 4; a++) cl[a] = K[2][a] * p[0] + K[3][a] * p[1] + K[4][a] * p[2] + K[5][a];
				for(int a = 0; a < 3; a++) N[a] = K[6][a] * n[0] + K[7][a] * n[1] + K[8][a] * n[2];
				for(int a = 0; a < 4; a++) L[a] = std::max(K[9][a] * N[0] + K[10][a] * N[1] + K[11][a] * N[2], 0.0f);
				float ax = p[0] - K[20][0], az = p[2] - K[20][1];
				float fade = std::min(std::max((std::sqrt(ax * ax + az * az) - K[20][2]) * K[20][3], 0.0f), K[21][0]);
				static const bool noFade = getenv("SM2_NOFADE") != nullptr; // to see where it counts
				if(noFade) fade = 0;
				uint32_t color = static_cast<uint32_t>(K[19][3] + std::floor(fade)) << 24;
				for(int a = 0; a < 3; a++) color |= static_cast<uint32_t>(std::min(std::max((K[12][a] + K[13][a] * t0 + K[14][a] * t1 + K[15][a] * L[0] + K[16][a] * L[1] + K[17][a] * L[2] + K[18][a] * L[3] + K[19][a]) * from.c[a], 0.0f), K[1][3])) << a * 8;
				float q = 1 / cl[3];
				v[j] = {std::floor(cl[0] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][1], std::floor(cl[1] * q * 16) * g_vu[PLACE][0] - g_vu[PLACE][2], std::floor(cl[2] * q * K[0][3]), color, from.st[0] * K[0][1] * q, from.st[1] * K[0][1] * q, q, static_cast<uint32_t>(g_vu[FOGS][1] * 255 + 0.5f)};
			}
			else if(g.vp->strips)
			{
				Strip from;
				memcpy(&from, g.streams[0] + idx[i + j] * sizeof(In), sizeof(In));
				v[j] = {from.x * g_vu[PLACE][0] - g_vu[PLACE][1], from.y * g_vu[PLACE][0] - g_vu[PLACE][2], from.z[0] + from.z[1] * g_vu[PLACE][3], from.color, from.s, from.t, from.q, static_cast<uint32_t>(g_vu[FOGS][1] * 255 + 0.5f)};
				if(g_vu[FOGS][0] != 0) abort();
			}
			else
			{
				memcpy(&v[j], g.streams[0] + idx[i + j] * sizeof(In), sizeof(In));
				if(!present && (g_vu[PLACE][0] != 1 || g_vu[PLACE][1] || g_vu[PLACE][2] || g_vu[PLACE][3] || g_vu[FOGS][0] != 1 || g_vu[FOGS][1])) abort();
			}
			float px = present ? v[j].x : v[j].x * g_vu[SCALE][0] + g_vu[SCALE][1], py = present ? v[j].y : v[j].y * g_vu[SCALE][2] + g_vu[SCALE][3];
			X[j] = px * g.sx + g.vx, Y[j] = py * g.sy + g.vy;
			Z[j] = present ? 0.5f : v[j].z * g_vu[DEPTH][0];
		}
		float area = (X[1] - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (Y[1] - Y[0]);
		static const char* watch = getenv("SM2_WATCH"); // x,y of the screen: the triangles there
		if(watch && !present && bandY0 == 0)
		{
			float wx = 0, wy = 0;
			sscanf(watch, "%f,%f", &wx, &wy);
			wx = (wx + 0.5f) / 960 * g.color->w, wy = (wy + 0.5f) / 544 * g.color->h;
			auto side = [&](int a, int b) { return ((X[b] - X[a]) * (wy - Y[a]) - (Y[b] - Y[a]) * (wx - X[a])) * (area > 0 ? 1 : -1) >= 0; };
			if(side(0, 1) && side(1, 2) && side(2, 0) && area) fprintf(stderr, "[WATCH] %dx%d kind %d depth %d write %d | colours %08X %08X %08X | %.0f,%.0f %.0f,%.0f %.0f,%.0f z %f %f %f | K19w %g K20 %g %g %g %g K21 %g\n", g.color->w, g.color->h, g.vp->strips, g.func, g.dwrite,
				v[0].color, v[1].color, v[2].color, X[0], Y[0], X[1], Y[1], X[2], Y[2], Z[0], Z[1], Z[2], g_vu[MESH + 19][3], g_vu[MESH + 20][0], g_vu[MESH + 20][1], g_vu[MESH + 20][2], g_vu[MESH + 20][3], g_vu[MESH + 21][0]);
		}
		if(area == 0 || !std::isfinite(area)) continue;
		int x0 = std::max<float>(g.x0, std::floor(std::min({X[0], X[1], X[2]}))), x1 = std::min<float>(std::min(g.x1, g.color->w - 1), std::ceil(std::max({X[0], X[1], X[2]})));
		int y0 = std::max<float>(std::max<int>(g.y0, bandY0), std::floor(std::min({Y[0], Y[1], Y[2]}))), y1 = std::min<float>(std::min<int>(std::min(g.y1, g.color->h - 1), bandY1), std::ceil(std::max({Y[0], Y[1], Y[2]})));
		if(y0 > y1 || x0 > x1) continue;
		float inv = 1 / area, s = area > 0 ? 1 : -1;
		auto edge = [&](int a, int b, float px, float py) {
			float e = ((X[b] - X[a]) * (py - Y[a]) - (Y[b] - Y[a]) * (px - X[a])) * s;
			if(e != 0) return e > 0;
			float dx = (X[b] - X[a]) * s, dy = (Y[b] - Y[a]) * s; // shared edges: drawn once
			return dy < 0 || (dy == 0 && dx > 0);
		};
		V4 col[3];
		for(int j = 0; j < 3; j++) col[j] = unpack(v[j].color);
		for(int y = y0; y <= y1; y++)
			for(int x = x0; x <= x1; x++)
			{
				float px = x + 0.5f, py = y + 0.5f;
				if(!edge(0, 1, px, py) || !edge(1, 2, px, py) || !edge(2, 0, px, py)) continue;
				covered++;
				float w1 = ((px - X[0]) * (Y[2] - Y[0]) - (X[2] - X[0]) * (py - Y[0])) * inv;
				float w2 = ((X[1] - X[0]) * (py - Y[0]) - (px - X[0]) * (Y[1] - Y[0])) * inv, w0 = 1 - w1 - w2;
				auto lerp3 = [&](float a, float b, float c) { return a * w0 + b * w1 + c * w2; };
				uint32_t& out = g.color->data[y * g.color->stride + x];
				if(present)
				{
					V4 t = Sample(lerp3(v[0].s, v[1].s, v[2].s), lerp3(v[0].t, v[1].t, v[2].t));
					out = 0xFF000000;
					for(int c = 0; c < 3; c++) out |= static_cast<uint32_t>(sat(t.c[c]) * 255 + 0.5f) << (c * 8);
					continue;
				}
				if(k.scissor && (px < u[SCISSOR][0] || py < u[SCISSOR][1] || px >= u[SCISSOR][2] || py >= u[SCISSOR][3])) continue;
				V4 vc, c;
				for(int n = 0; n < 4; n++) vc.c[n] = lerp3(col[0].c[n], col[1].c[n], col[2].c[n]);
				c = vc;
				if(k.tex)
				{
					float q = lerp3(v[0].q, v[1].q, v[2].q), uv[2] = {lerp3(v[0].s, v[1].s, v[2].s) / q, lerp3(v[0].t, v[1].t, v[2].t) / q};
					for(int n = 0; n < 2; n++)
					{
						unsigned mode = n ? k.clampT : k.clampS;
						if(mode == 1) uv[n] = std::min(std::max(uv[n] * u[TEXSIZE][n], u[CLAMP][n] + 0.5f), u[CLAMP][n + 2] + 0.5f) * u[TEXSIZE][n + 2];
						else if(mode == 2)
						{
							float m = u[CLAMP][n];
							uv[n] = (std::fmod(std::fmod(std::floor(uv[n] * u[TEXSIZE][n]), m) + m, m) + u[CLAMP][n + 2] + 0.5f) * u[TEXSIZE][n + 2];
						}
					}
					V4 t = Sample(uv[0] * u[MISC][2], uv[1] * u[MISC][3]);
					if(k.rgb24) t.c[3] = u[MISC][0];
					for(int n = 0; n < 3; n++) c.c[n] = k.function == 0 ? sat(t.c[n] * vc.c[n] * R) : k.function == 1 ? t.c[n] : sat(t.c[n] * vc.c[n] * R + vc.c[3]);
					if(k.texAlpha) c.c[3] = k.function == 0 ? sat(t.c[3] * vc.c[3] * (smoke ? R + R - 0.015625f : R)) : k.function == 2 ? sat(t.c[3] + vc.c[3]) : t.c[3];
				}
				if(k.atst != 1)
				{
					float a = std::floor(c.c[3] * 255 + 0.5f), r = u[MISC][1];
					if(smoke) r = 0.00392f;
					const bool keep[8] = {false, true, c.c[3] < r, c.c[3] < r, a == r, c.c[3] >= r, c.c[3] >= r, a != r}; // GsAlphaLimit
					if(keep[k.atst] == !!k.atstInverse) continue;
				}
				float z = lerp3(Z[0], Z[1], Z[2]);
				float* d = g.depth->data ? g.depth->data + y * g.depth->stride + x : nullptr;
				if(d && g.func != SCE_GXM_DEPTH_FUNC_ALWAYS && !(g.func == SCE_GXM_DEPTH_FUNC_GREATER_EQUAL ? z >= *d : g.func == SCE_GXM_DEPTH_FUNC_GREATER ? z > *d : false)) continue;
				if(d && g.dwrite) *d = z;
				drawn++;
				if(g.noColor) continue;
				float fog = lerp3((v[0].fog & 255) / 255.0f, (v[1].fog & 255) / 255.0f, (v[2].fog & 255) / 255.0f);
				if(k.fog) for(int n = 0; n < 3; n++) c.c[n] += (u[FOG][n] - c.c[n]) * fog;
				if(k.blend && k.fixed)
				{
					V4 dst = unpack(out);
					float f = c.c[3] * u[BCD][0] * R + u[BCD][2], own = sat(u[BAB][0] + u[BAB][1] * f);
					if(!smoke) for(int n = 0; n < 3; n++) c.c[n] = sat(c.c[n] * own);
					if(!smoke) c.c[3] += (sat(f) - c.c[3]) * u[BAB][2];
					auto factor = [&](unsigned w) -> float {
						switch(w)
						{
						case SCE_GXM_BLEND_FACTOR_ZERO: return 0;
						case SCE_GXM_BLEND_FACTOR_ONE: return 1;
						case SCE_GXM_BLEND_FACTOR_SRC_ALPHA: return c.c[3];
						case SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA: return 1 - c.c[3];
						case SCE_GXM_BLEND_FACTOR_DST_ALPHA: return dst.c[3];
						case SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA: return 1 - dst.c[3];
						}
						abort();
					};
					float fs = factor(g.fp->src), fd = factor(g.fp->dst);
					for(int n = 0; n < 3; n++) c.c[n] = sat(g.fp->func == SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT ? dst.c[n] * fd - c.c[n] * fs : c.c[n] * fs + dst.c[n] * fd);
				}
				else if(k.blend)
				{
					V4 dst = unpack(out);
					float f = (c.c[3] * u[BCD][0] + dst.c[3] * u[BCD][1]) * R + u[BCD][2];
					for(int n = 0; n < 3; n++)
					{
						float ab = c.c[n] * (u[BAB][0] - u[BAB][2]) + dst.c[n] * (u[BAB][1] - u[BAB][3]);
						c.c[n] = sat(ab * f + c.c[n] * u[BCD][3] + dst.c[n] * u[FOG][3]);
					}
					for(int n = 0; n < 4; n++) c.c[n] = dst.c[n] + (c.c[n] - dst.c[n]) * u[MASK][n];
				}
				static const unsigned bit[4] = {SCE_GXM_COLOR_MASK_R, SCE_GXM_COLOR_MASK_G, SCE_GXM_COLOR_MASK_B, SCE_GXM_COLOR_MASK_A};
				uint32_t r = out;
				for(int n = 0; n < 4; n++)
					if(g.fp->mask & bit[n]) r = (r & ~(255u << (n * 8))) | static_cast<uint32_t>(sat(c.c[n]) * 255 + 0.5f) << (n * 8);
				out = r;
			}
	}
	if(g_countPixels) g_covered += covered, g_drawn += drawn;
}
