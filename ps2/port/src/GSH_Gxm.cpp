#include "Sm2Probe.h"
#include "GSH_Gxm.h"
#include "images.h"
#include "gs/GsPixelFormats.h"
#include "gs/GsTransferRange.h"
#include "gs_swizzle.h"
#include "vu1_scene.h"
#include "vu1_people.h"
#include "vu1_building.h"
#include "vu1_box.h"
#include "xxhash.h"
#include "bench.h"
#include "menu.h"
#include <algorithm>
#include <cmath>
#include <cstring>

int g_hostStrips = 1; // the GPU reads the vertices where the geometry's threads write them
int g_hostMeshes = 1; // and does the work of a program of VU1 for them, see GS_MESH_VS
int g_hostIndexLists = 1; // 1: the triangles of the models are kept in the memory of the GPU
int g_hostSameDraw = 1; // 1: what a draw's registers come to is kept for the next one
int g_hostShuffle = 1; // 1: a copy of a target onto itself, as 16 bits, is not done
int g_hostPalettes = 1; // the same for palettes
int g_hostConversions = 1; // the textures that the game has unpacked by the GS are kept from one picture to the next
int g_hostSmoke = 1;  // tests: 0, smoke, fire and halos by the program of all the rest
int g_hostLayers = 1; // tests: how many times what is blended is drawn, as much smoke would
int g_hostBlend = 0; // 0 GXM's blending, 1 the exact formulas with FRAGCOLOR (the Mac's reference)
uint8* g_hostEeRam = nullptr;
// "journal=2" in options.txt: contents of textures and palettes as they come,
// to compare two machines (sim/textures.py)
bool g_hostTrace = false;

using namespace Gxm;


static unsigned Align(unsigned v, unsigned a) { return (v + a - 1) & ~(a - 1); }
static bool Is16(uint32 psm) { return psm == CGSHandler::PSMCT16 || psm == CGSHandler::PSMCT16S; }

CGSH_Gxm::STORAGE::~STORAGE()
{
	if(data) owner->m_garbage.emplace_back(data, lastUse);
}

CGSH_Gxm::CGSH_Gxm()
    : CGSHandler(true)
{
	m_packedVertices = true;
}

// for images.cpp
volatile uint32 g_hostScenes = 0, g_hostImages = 0, g_hostContentsDropped = 0;
volatile uint32* g_hostGpuDone = nullptr;
volatile uint32 g_hostSceneKind[HOST_SCENES];

CGSHandler::FactoryFunction CGSH_Gxm::GetFactoryFunction()
{
	return []() { return new CGSH_Gxm(); };
}

CGSH_Gxm::STATS CGSH_Gxm::FetchStats()
{
	auto s = m_stats;
	s.records = m_records.size() - 1 - m_freeRecords.size(), s.contents = m_contents.size(), s.contentBytes = m_contentBytes;
	m_stats = {};
	s.areasShort = m_vertexAreasShort.exchange(0, std::memory_order_relaxed);
	return s;
}

//--------------------------------------------------------------- set-up

void HostThreadStart(const char*);

void CGSH_Gxm::InitializeImpl()
{
	HostThreadStart("gs"); // runs on the GS thread
	m_fixedBlend = g_hostBlend != 1; // the console's compiler refuses FRAGCOLOR
	if(!Gxm::Init("ux0:data/sm2vita/shaders"))
	{
		HostLog("[GS] GXM initialisation failed");
		return;
	}
	m_vsShader = LoadShader("gs_vs", GS_VS, false);
	if(g_hostMeshes) m_meshVs = LoadShader("gs_mesh_vs", GS_MESH_VS, false), m_sceneVs = LoadShader("gs_scene_vs", GS_SCENE_VS, false), m_boxVs = LoadShader("gs_box_vs", GS_BOX_VS, false), m_peopleVs = LoadShader("gs_people_vs", GS_PEOPLE_VS, false),
		m_buildingVs = LoadShader("gs_building_vs", GS_BUILDING_VS, false), m_mirrorVs = LoadShader("gs_mirror_vs", GS_MIRROR_VS, false);
	m_presentVs = LoadShader("present_vs", PRESENT_VS, false);
	m_presentFs = LoadShader("present_fs", PRESENT_FS, true);
	if(!m_vsShader.program || !m_presentVs.program || !m_presentFs.program) return;

	auto makeVertexProgram = [](const SHADER& shader, uint32 kind, SceGxmVertexProgram** out) {
		static const struct
		{
			const char* name;
			uint16 offset;
			uint8 format, count, stream;
		} layouts[9][7] = {
		    {
		        {"aPos", 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3}, // VTX
		        {"aDepth", 8, SCE_GXM_ATTRIBUTE_FORMAT_F32, 1},
		        {"aCol", 12, SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4},
		        {"aStq", 16, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3},
		        {"aFog", 28, SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4},
		    },
		    {
		        {"aPos", offsetof(GPU_VERTEX, x), SCE_GXM_ATTRIBUTE_FORMAT_U16, 3},
		        {"aDepth", offsetof(GPU_VERTEX, z), SCE_GXM_ATTRIBUTE_FORMAT_U16, 2},
		        {"aCol", offsetof(GPU_VERTEX, rgba), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4},
		        {"aStq", offsetof(GPU_VERTEX, s), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3},
		        {"aFog", offsetof(GPU_VERTEX, noDraw), SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4}, // not used, see uFogs
		    },
		    {
		        {"aPos", offsetof(MESH_VERTEX, position), SCE_GXM_ATTRIBUTE_FORMAT_S16, 3},
		        {"aNormal", offsetof(MESH_VERTEX, normalY), SCE_GXM_ATTRIBUTE_FORMAT_U8, 2},
		        {"aSt", offsetof(MESH_VERTEX, st), SCE_GXM_ATTRIBUTE_FORMAT_S16, 2},
		        {"aCol", offsetof(MESH_VERTEX, color), SCE_GXM_ATTRIBUTE_FORMAT_U8, 4},
		    },
		    {
		        {"aPos", offsetof(MESH_VERTEX, position), SCE_GXM_ATTRIBUTE_FORMAT_U16, 3},
		        {"aNormal", offsetof(MESH_VERTEX, normalY), SCE_GXM_ATTRIBUTE_FORMAT_U8, 2},
		        {"aSt", offsetof(MESH_VERTEX, st), SCE_GXM_ATTRIBUTE_FORMAT_S16, 2},
		        {"aCol", offsetof(MESH_VERTEX, color), SCE_GXM_ATTRIBUTE_FORMAT_U8, 4},
		    },
		    {
		        {"aPos", offsetof(SCENE_VERTEX, position), SCE_GXM_ATTRIBUTE_FORMAT_S16, 3},
		        {"aNormal", offsetof(SCENE_VERTEX, normalY), SCE_GXM_ATTRIBUTE_FORMAT_U8, 2},
		        {"aSt", offsetof(SCENE_VERTEX, st), SCE_GXM_ATTRIBUTE_FORMAT_S16, 2},
		        {"aCol", offsetof(SCENE_VERTEX, color), SCE_GXM_ATTRIBUTE_FORMAT_U8, 4},
		    },
		    {
		        {"aCorner", offsetof(BOX_CORNER, corner), SCE_GXM_ATTRIBUTE_FORMAT_S8, 4},
		        {"aPick", offsetof(BOX_CORNER, pick), SCE_GXM_ATTRIBUTE_FORMAT_S8, 4},
		        {"aNormal", offsetof(BOX_CORNER, normal), SCE_GXM_ATTRIBUTE_FORMAT_S8, 4},
		        {"aBase", offsetof(BOX_DATA, x), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2, 1},
		        {"aSize", offsetof(BOX_DATA, y), SCE_GXM_ATTRIBUTE_FORMAT_U16, 4, 1},
		        {"aTex", offsetof(BOX_DATA, width), SCE_GXM_ATTRIBUTE_FORMAT_U8, 4, 1},
		        {"aSide", 0, SCE_GXM_ATTRIBUTE_FORMAT_S8, 4, 2},
		    },
		    {
		        {"aPos", offsetof(SCENE_VERTEX, position), SCE_GXM_ATTRIBUTE_FORMAT_S16, 3},
		        {"aNormal", offsetof(SCENE_VERTEX, normalY), SCE_GXM_ATTRIBUTE_FORMAT_U8, 2},
		        {"aSt", offsetof(SCENE_VERTEX, st), SCE_GXM_ATTRIBUTE_FORMAT_S16, 2},
		        {"aCol", offsetof(SCENE_VERTEX, color), SCE_GXM_ATTRIBUTE_FORMAT_U8, 4},
		    },
		    {
		        {"aPos", offsetof(BUILDING_VERTEX, place), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3},
		        {"aSt", offsetof(BUILDING_VERTEX, st), SCE_GXM_ATTRIBUTE_FORMAT_F32, 2},
		        {"aCol", offsetof(BUILDING_VERTEX, face), SCE_GXM_ATTRIBUTE_FORMAT_U8, 4},
		    },
		    {
		        {"aPos", offsetof(BUILDING_VERTEX, place), SCE_GXM_ATTRIBUTE_FORMAT_F32, 3},
		        {"aCol", offsetof(BUILDING_VERTEX, face), SCE_GXM_ATTRIBUTE_FORMAT_U8, 4},
		    },
		};
		static_assert(sizeof(GPU_VERTEX) == sizeof(VTX));
		SceGxmVertexAttribute attributes[7];
		unsigned count = 0;
		for(auto& l : layouts[kind])
		{
			if(!l.name) continue;
			// the compiler drops the attributes a program does not read
			auto param = sceGxmProgramFindParameterByName(shader.program, l.name);
			if(!param) continue;
			auto& a = attributes[count++];
			a.streamIndex = l.stream;
			a.offset = l.offset;
			a.format = l.format;
			a.componentCount = l.count;
			a.regIndex = sceGxmProgramParameterGetResourceIndex(param);
		}
		const bool boxes = kind == KIND_BOXES;
		SceGxmVertexStream streams[3] = {{static_cast<uint16>(boxes ? sizeof(BOX_CORNER) : kind >= KIND_BUILDING ? sizeof(BUILDING_VERTEX) : kind >= KIND_MESH ? sizeof(MESH_VERTEX) : sizeof(VTX)), SCE_GXM_INDEX_SOURCE_INDEX_16BIT}, {sizeof(BOX_DATA), SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT}, {sizeof(BOX_SIDES), SCE_GXM_INDEX_SOURCE_INSTANCE_16BIT}};
		int r = sceGxmShaderPatcherCreateVertexProgram(patcher, shader.id, attributes, count, streams, boxes ? 3 : 1, out);
		if(r < 0) HostLog("[GS] vertex program: %08X", r);
		return r >= 0;
	};
	if(!makeVertexProgram(m_vsShader, KIND_CPU, &m_vertexProgram)) return;
	bool strips = makeVertexProgram(m_vsShader, KIND_STRIPS, &m_stripProgram);
	bool meshes = strips && m_meshVs.program && makeVertexProgram(m_meshVs, KIND_MESH, &m_meshPrograms[0]) && makeVertexProgram(m_meshVs, KIND_MESH_UNSIGNED, &m_meshPrograms[1]) &&
	              m_sceneVs.program && makeVertexProgram(m_sceneVs, KIND_SCENE, &m_sceneProgram) &&
	              m_boxVs.program && makeVertexProgram(m_boxVs, KIND_BOXES, &m_boxProgram) &&
	              m_peopleVs.program && makeVertexProgram(m_peopleVs, KIND_PEOPLE, &m_peopleProgram) &&
	              m_buildingVs.program && makeVertexProgram(m_buildingVs, KIND_BUILDING, &m_buildingProgram) && m_mirrorVs.program && makeVertexProgram(m_mirrorVs, KIND_MIRROR, &m_mirrorProgram);
	if(!makeVertexProgram(m_presentVs, KIND_CPU, &m_presentVertexProgram)) return;
	auto findAll = [](const SHADER& shader, MESH_PARAMS& params, uint32 constants) {
		params.scale.Find(shader.program, "uScale", 4), params.depth.Find(shader.program, "uDepth", 4), params.place.Find(shader.program, "uPlace", 4), params.fogs.Find(shader.program, "uFogs", 4);
		if(constants) params.mesh.Find(shader.program, "uMesh", constants * 4);
		return params.scale.param && params.depth.param && params.place.param && params.fogs.param && (!constants || params.mesh.param);
	};
	findAll(m_vsShader, m_params, 0);
	if(meshes)
	{
		if(!findAll(m_meshVs, m_meshParams, MESH_CONSTANTS::COUNT) || !findAll(m_sceneVs, m_sceneParams, SCENE_USED) || !findAll(m_boxVs, m_boxParams, BOX_USED) || !findAll(m_peopleVs, m_peopleParams, PEOPLE_USED) || !findAll(m_buildingVs, m_buildingParams, BUILDING_USED) || !findAll(m_mirrorVs, m_mirrorParams, MIRROR_USED)) meshes = false;
		m_boxTables = static_cast<BOX_TABLES*>(shared.Alloc(sizeof(g_boxTables), 16));
		if(m_boxTables) memcpy(m_boxTables, &g_boxTables, sizeof(g_boxTables));
		else meshes = false;
	}
	int r = sceGxmShaderPatcherCreateFragmentProgram(patcher, m_presentFs.id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4,
	                                                 SCE_GXM_MULTISAMPLE_NONE, nullptr, m_presentVs.program, &m_presentFragmentProgram);
	if(r < 0)
	{
		HostLog("[GS] present program: %08X", r);
		return;
	}
	InitMenu();
	InitShadows();

	for(int i = 0; i < SCREEN_BUFFERS; i++)
	{
		m_screen[i] = vram.Alloc(SCREEN_W * SCREEN_H * 4, 256);
		if(!m_screen[i]) return;
		memset(m_screen[i], 0, SCREEN_W * SCREEN_H * 4);
		sceGxmColorSurfaceInit(&m_screenSurface[i], SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
		                       SCE_GXM_COLOR_SURFACE_SCALE_NONE, SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SCREEN_W, SCREEN_H, SCREEN_W, m_screen[i]);
		sceGxmSyncObjectCreate(&m_screenSync[i]);
	}
	sceGxmDepthStencilSurfaceInitDisabled(&m_noDepth);

	for(auto& f : m_frames)
	{
		f.vertices = static_cast<uint8*>(shared.Alloc(VERTEX_BYTES, 256));
		f.indices = static_cast<uint16*>(shared.Alloc(INDEX_BYTES, 256));
		if(!f.vertices || !f.indices)
		{
			HostLog("[GS] frame buffers: out of GPU memory");
			return;
		}
	}
	auto palettes = static_cast<uint8*>(shared.Alloc(PALETTES_256 * 1024 + PALETTES_16 * 64, 256));
	if(!palettes)
	{
		HostLog("[GS] palettes: out of GPU memory");
		return;
	}
	for(int i = 0; i < PALETTES_256; i++) m_paletteRooms[1].push_back({palettes + i * 1024, 0});
	for(int i = 0; i < PALETTES_16; i++) m_paletteRooms[0].push_back({palettes + PALETTES_256 * 1024 + i * 64, 0});
	if(auto areas = g_hostIndexLists ? static_cast<uint16*>(shared.Alloc(INDEX_AREAS * INDEX_AREA, 256)) : nullptr)
	{
		for(int i = 0; i < INDEX_AREAS; i++) m_indexAreas[i] = areas + i * (INDEX_AREA / 2);
		m_indexLists.resize(INDEX_LISTS), m_indexSeen.resize(8192);
	}
	for(int i = 0; i < VERTEX_AREAS && strips && g_hostStrips; i++)
	{
		auto area = static_cast<GPU_VERTEX*>(shared.Alloc(VERTEX_AREA_SIZE * sizeof(GPU_VERTEX), 256));
		if(!area) break;
		m_freeVertexAreas.push_back(area);
	}
	m_gpuVertices = !m_freeVertexAreas.empty();
	m_gpuMeshes = m_gpuVertices && meshes && g_hostMeshes;
	HostLog("[GS] buildings by the GPU: %s", m_gpuMeshes ? "yes" : meshes ? "no" : "no program");
	HostLog("[GS] %u areas for the vertices of the geometry's threads", static_cast<unsigned>(m_freeVertexAreas.size()));
	m_fenceAddress = sceGxmGetNotificationRegion();
	m_fenceAddress[1] = g_hostScenes;
	g_hostGpuDone = m_fenceAddress;
	*m_fenceAddress = 0;
	m_ready = true;
	m_smoke[0].shader = LoadShader("gs_smoke_fs", GS_SMOKE_FS, true), m_smoke[1].shader = LoadShader("gs_smoke_test_fs", GS_SMOKE_TEST_FS, true);
	for(auto& s : m_smoke)
		if(s.shader.program) s.uniformBytes = sceGxmProgramGetDefaultUniformBufferSize(s.shader.program);
#ifdef GPUBENCH
	GpuBench();
#endif
	HostLog("[GS] ready, %u KB of video memory used", static_cast<unsigned>(vram.GetUsed() / 1024));
}

void CGSH_Gxm::ReleaseImpl()
{
	if(!m_ready) return;
	EndScene();
	sceGxmFinish(context);
	sceGxmDisplayQueueFinish();
	m_ready = false;
}

void CGSH_Gxm::ResetImpl()
{
	CGSHandler::ResetImpl();
	if(m_ready)
	{
		EndScene();
		sceGxmFinish(context);
		m_doneFrame = m_frameNumber;
	}
	m_textures.Flush();
	ForgetUploads();
	DropContents();
	for(auto& t : m_targets) m_garbage.emplace_back(t->pixels, m_frameNumber);
	for(auto& d : m_depths) m_garbage.emplace_back(d->mem, m_frameNumber);
	m_targets.clear();
	m_depths.clear();
	m_state.valid = false;
	m_vtxCount = 0;
	m_batchVertices = m_batchIndices = 0;
	m_batchKind = KIND_CPU;
	m_primType = PRIM_INVALID;
	m_stateDirty = true;
	m_clutSerial++;
	m_converted.clear();
	ForgetPalettes();
}

//--------------------------------------------------------------- frames

void CGSH_Gxm::CollectGarbage(bool wait)
{
	if(wait)
	{
		EndScene();
		sceGxmFinish(context);
		m_doneFrame = m_frameNumber;
		m_stats.waits++;
	}
	else
	{
		m_doneFrame = std::max<uint32>(m_doneFrame, static_cast<uint32>(*m_fenceAddress));
	}
	auto keep = std::partition(m_garbage.begin(), m_garbage.end(), [this](auto& g) { return g.second > m_doneFrame; });
	for(auto it = keep; it != m_garbage.end(); ++it) vram.Free(it->first);
	m_garbage.erase(keep, m_garbage.end());

	// not those of this frame, in any case: the batch being built may use them
	auto inUse = std::partition(m_usedVertexAreas.begin(), m_usedVertexAreas.end(), [this](auto& a) { return a.second > m_doneFrame || a.second == m_frameNumber; });
	if(inUse != m_usedVertexAreas.end())
	{
		std::lock_guard<std::mutex> lock(m_vertexAreaMutex);
		for(auto it = inUse; it != m_usedVertexAreas.end(); ++it) m_freeVertexAreas.push_back(it->first);
	}
	m_usedVertexAreas.erase(inUse, m_usedVertexAreas.end());
}

CGSH_Gxm::GPU_VERTEX* CGSH_Gxm::TakeVertexArea()
{
	std::lock_guard<std::mutex> lock(m_vertexAreaMutex);
	if(m_freeVertexAreas.empty()) return m_vertexAreasShort.fetch_add(1, std::memory_order_relaxed), nullptr;
	auto area = m_freeVertexAreas.back();
	m_freeVertexAreas.pop_back();
	return area;
}

void CGSH_Gxm::GiveVertexArea(GPU_VERTEX* area)
{
	std::lock_guard<std::mutex> lock(m_vertexAreaMutex);
	m_freeVertexAreas.push_back(area);
}

// called after the frame's last scene, which signals m_frameNumber
void CGSH_Gxm::NextFrame()
{
	m_frames[m_frameNumber % FRAMES].fence = m_frameNumber;
	m_frameNumber++;
	auto& next = m_frames[m_frameNumber % FRAMES];
	if(next.fence > *m_fenceAddress)
	{
		HOST_ZONE zone(HOST_GS, GS_WAIT_GPU);
		SceGxmNotification n = {m_fenceAddress, next.fence};
		sceGxmNotificationWait(&n);
	}
	m_vertexPos = m_indexPos = 0;
	if(m_colorsFrom.size() > MOST_COLORS) m_colorsFrom.clear();
	m_textures.NextPicture();
	if(m_colors.size() > MOST_COLORS && !(m_frameNumber & 31)) // thousands of them: 4 ms
		m_colors.RemoveIf([this](auto& colors) { return colors->lastUse + 60 < m_frameNumber; });
	m_shareSerial++;
	RecycleTargets();
	m_replacedCount = 0;
	if(m_contentBytes > CONTENT_BYTES && !(m_frameNumber & 15)) DropContents();
#ifdef SM2_CHECK_RECORDS
	if(uint32 wrong = CollectRecords()) HostLog("[GS] %u records are wrong", wrong);
#endif
	CollectGarbage(false);
}

// out of room for this frame's vertices: let the GPU catch up, start over
void CGSH_Gxm::RingFull()
{
	CollectGarbage(true);
	m_stats.waitsRing++;
	m_shareSerial++;
	m_vertexPos = m_indexPos = 0;
	m_state.valid = false;
}

//--------------------------------------------------------------- targets

// Smooth edges (option lissage: 0 = none, 1 = two samples for each pixel, 2 = four, 0.2 ms of an image at most). The images only: what is drawn aside (shadows, lights) is
// blurred anyway. The samples stay in the GPU's own memory, their average goes to the image; the depth is kept for each of them,
// because an image is drawn in several scenes. The mode depends on the width alone: programs and depth buffers follow it.
int g_hostSmooth = 2, g_hostSmoothWanted = 2; // the second: what the settings page asks for, taken between two images
static SceGxmMultisampleMode Smooth(uint32 width)
{
	return !g_hostSmooth || width < 512 ? SCE_GXM_MULTISAMPLE_NONE : g_hostSmooth == 1 ? SCE_GXM_MULTISAMPLE_2X : SCE_GXM_MULTISAMPLE_4X;
}

SceGxmRenderTarget* CGSH_Gxm::GetRenderTarget(uint32 width, uint32 height, SceGxmMultisampleMode samples)
{
	auto& rt = m_renderTargets[width << 16 | height | samples << 12]; // (never more than 1024 rows)
	if(!rt)
	{
		SceGxmRenderTargetParams params = {};
		params.width = width;
		params.height = height;
		params.scenesPerFrame = 8;
		params.multisampleMode = samples;
		params.driverMemBlock = -1;
		int r = sceGxmCreateRenderTarget(&params, &rt);
		if(r < 0) HostLog("[GS] render target %ux%u: %08X", width, height, r);
	}
	return rt;
}

void CGSH_Gxm::SetTargetMemory(TARGET& t, void* mem)
{
	t.pixels = static_cast<uint32*>(mem);
	int r = sceGxmColorSurfaceInit(&t.surface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR,
	                               Smooth(t.width) == SCE_GXM_MULTISAMPLE_NONE ? SCE_GXM_COLOR_SURFACE_SCALE_NONE : SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE,
	                               SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, t.width, TARGET_HEIGHT, t.width, mem);
	if(r < 0) HostLog("[GS] target %05X width %u: %08X", t.basePtr, t.width, r);
	sceGxmTextureInitLinear(&t.texture, mem, SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, t.width, TARGET_HEIGHT, 0);
}

CGSH_Gxm::TargetPtr CGSH_Gxm::FindTarget(uint32 basePtr, uint32 width, uint32 psm, bool create)
{
	if(auto& t = m_sceneTarget; m_inScene && t->basePtr == basePtr && t->width == width && Is16(t->psm) == Is16(psm))
	{
		LookAtNotes(t);
		return t;
	}
	for(auto& t : m_targets)
	{
		// CT32 and CT24 share a layout: one surface, alpha masked
		if(t->basePtr == basePtr && t->width == width && Is16(t->psm) == Is16(psm))
		{
			LookAtNotes(t);
			return t;
		}
	}
	if(!create || width == 0 || width > 1024) return nullptr;
	auto t = MakeLocal<TARGET>();
	t->basePtr = basePtr;
	t->width = width;
	t->psm = psm;
	uint32 bytes = width * TARGET_HEIGHT * 4;
	void* mem = AllocTexture(bytes);
	if(!mem) return nullptr;
	SetTargetMemory(*t, mem);
	t->lastUse = m_frameNumber;
	t->seen = m_notes;
	m_targets.push_back(t);
	HostLog("[GS] new target %06X width %u psm %02X", basePtr, width, psm);
	return t;
}

// pages written by transfers since the target was drawn: GS memory -> surface
void CGSH_Gxm::RefreshTarget(const TargetPtr& t, uint32 maxY)
{
	LookAtNotes(t);
	if(t->cleared) FillTarget(t);
	auto page = CGsPixelFormats::GetPsmPageSize(t->psm);
	uint32 height = std::min<uint32>(Align(maxY, page.second), TARGET_HEIGHT);
	if(height > t->height)
	{
		// more rows than so far: they come from GS memory
		if(t->height) RefreshTarget(t, t->height);
		uint32 known = t->height / page.second;
		t->height = height;
		t->area.SetArea(t->psm, t->basePtr, t->width, height);
		t->area.Invalidate(t->basePtr, t->area.GetSize());
		if(known) t->area.ClearDirtyPages({0, 0, t->area.GetAreaPageRect().width, known});
	}
	if(!t->area.HasDirtyPages()) return;
	if(t->drawn && t->lastUse > *m_fenceAddress) // the GPU may still be drawing into it
	{
		auto dirty = t->area.GetDirtyPageRect(), all = t->area.GetAreaPageRect();
		void* fresh = nullptr;
		if(dirty.width == all.width && dirty.height == all.height)
		{
			// nothing of it is kept: other memory, no need to wait
			if(t == m_sceneTarget) EndScene();
			fresh = AllocTexture(t->width * TARGET_HEIGHT * 4);
		}
		if(fresh)
		{
			m_garbage.emplace_back(t->pixels, t->lastUse);
			SetTargetMemory(*t, fresh);
			m_stats.renames++;
		}
		else
		{
			CollectGarbage(true);
			m_stats.waitsTarget++;
		}
	}
	TouchRange(t->basePtr, t->area.GetSize(), READ);
	while(t->area.HasDirtyPages())
	{
		auto rect = t->area.GetDirtyPageRect();
		t->area.ClearDirtyPages(rect);
		uint32 x0 = rect.x * page.first, y0 = rect.y * page.second;
		uint32 x1 = std::min(x0 + rect.width * page.first, t->width);
		m_stats.targetBytes += (x1 - x0) * rect.height * page.second * 4;
		uint32 y1 = std::min<uint32>(y0 + rect.height * page.second, TARGET_HEIGHT);
		if(!Is16(t->psm))
		{
			GsSwizzle::Decode<GsSwizzle::C32>(m_pRAM, t->basePtr, t->width / 64, reinterpret_cast<uint8*>(t->pixels), t->width * 4, x0, y0, x1 - x0, y1 - y0);
			continue;
		}
		CGsPixelFormats::CPixelIndexorPSMCT16 i16(m_pRAM, t->basePtr, t->width / 64);
		for(uint32 y = y0; y < y1; y++)
		{
			auto dst = t->pixels + y * t->width;
			for(uint32 x = x0; x < x1; x++)
			{
				uint32 c = i16.GetPixel(x, y);
				dst[x] = (c & 0x1F) << 3 | (c & 0x3E0) << 6 | (c & 0x7C00) << 9 | (c & 0x8000) << 16;
			}
		}
	}
}

// the clear that SplitClear gave to the depth buffer alone, now that the colours are used
void CGSH_Gxm::FillTarget(const TargetPtr& t)
{
	t->cleared = false;
	uint32 rows = t->clearRows;
	DiscardTarget(t, rows * 2);
	if(t->drawn && t->lastUse > *m_fenceAddress) CollectGarbage(true);
	std::fill_n(t->pixels, t->width * rows, t->clearColor[0]);
	std::fill_n(t->pixels + t->width * rows, t->width * rows, t->clearColor[1]);
}

// rows [0, y1) are about to be overwritten: nothing to read from GS memory
void CGSH_Gxm::DiscardTarget(const TargetPtr& t, uint32 y1)
{
	LookAtNotes(t);
	if(t->cleared && y1 < t->clearRows * 2) FillTarget(t);
	t->cleared = false;
	auto page = CGsPixelFormats::GetPsmPageSize(t->psm);
	uint32 height = std::min<uint32>(Align(y1, page.second), TARGET_HEIGHT);
	if(height > t->height)
	{
		if(t->height) RefreshTarget(t, t->height);
		t->height = height;
		t->area.SetArea(t->psm, t->basePtr, t->width, height);
	}
	uint32 rows = y1 / page.second;
	if(rows) t->area.ClearDirtyPages({0, 0, t->area.GetAreaPageRect().width, rows});
}

bool CGSH_Gxm::IsDrawn(uint32 address, uint32 size)
{
	for(auto& t : m_targets)
	{
		if(t->drawn && t->height && address < t->basePtr + t->area.GetSize() && t->basePtr < address + size) return true;
	}
	return false;
}

void CGSH_Gxm::InvalidateTargets(uint32 address, uint32 size)
{
	const uint32 at = m_notes++ % NOTES;
	m_noteLo[at] = address, m_noteHi[at] = address + size, m_noteUse[at] = ++m_uses;
	// none may miss any: a target can hold what the GPU drew, which GS memory does not
	if(at == NOTES - 1)
		for(auto& t : m_targets) LookAtNotes(t);
}

// To be called before anything that reads or changes height, cleared, area or usedAt
void CGSH_Gxm::LookAtNotes(const TargetPtr& t)
{
	const uint32 from = t->seen, to = m_notes;
	t->seen = to;
	if(to == from || !t->height) return;
	uint32 begin, end;
	// the latest note before k that touches it, 0: none
	auto next = [&](uint32 k) -> uint32 {
		const uint32x4_t begins = vdupq_n_u32(begin), ends = vdupq_n_u32(end);
		while(k != from)
		{
			const uint32 at = (k - 1) % NOTES;
			if(k - from >= 4 && at >= 3)
			{
				const uint32x4_t both = vandq_u32(vcltq_u32(begins, vld1q_u32(m_noteHi + at - 3)), vcltq_u32(vld1q_u32(m_noteLo + at - 3), ends));
				if(!vget_lane_u64(vreinterpret_u64_u16(vmovn_u32(both)), 0)) { k -= 4; continue; }
			}
			if(begin < m_noteHi[at] && m_noteLo[at] < end) return k;
			k--;
		}
		return from;
	};
	auto place = [&]() { begin = t->basePtr, end = begin + t->area.GetSize(); };
	place();
	uint32 k = next(to);
	if(k == from) return;
	if(t->cleared) // it may have more rows after that
	{
		FillTarget(t);
		place();
		k = next(to);
	}
	// once all of it is out of date, the older ones have nothing to add
	for(; k != from; k = next(k - 1))
	{
		const uint32 at = (k - 1) % NOTES;
		// CGsCachedArea counts pages from the target's start: clip first
		const uint32 lo = std::max(m_noteLo[at], begin);
		t->area.Invalidate(lo, m_noteHi[at] - lo);
		t->usedAt = std::max(t->usedAt, m_noteUse[at]);
		if(t->area.IsAllDirty()) break;
	}
}

// the game moves its shadow targets around: free those it has left
void CGSH_Gxm::RecycleTargets()
{
	const uint32 idle = 150;
	auto old = [&](auto& t) {
		if(t->lastUse + idle > m_frameNumber) return false;
		m_garbage.emplace_back(t->Memory(), t->lastUse);
		return true;
	};
	m_targets.erase(std::remove_if(m_targets.begin(), m_targets.end(), [&](auto& t) { return t->width < 512 && old(t); }), m_targets.end());
	m_depths.erase(std::remove_if(m_depths.begin(), m_depths.end(), [&](auto& d) { return d->width < 512 && old(d); }), m_depths.end());
}

CGSH_Gxm::DepthPtr CGSH_Gxm::FindDepth(uint32 basePtr, uint32 width)
{
	if(auto& d = m_sceneDepth; m_inScene && d && d->basePtr == basePtr && d->width == width)
	{
		d->lastUse = m_frameNumber;
		return d;
	}
	for(auto& d : m_depths)
		if(d->basePtr == basePtr && d->width == width)
		{
			d->lastUse = m_frameNumber;
			return d;
		}
	auto d = MakeLocal<DEPTH>();
	d->lastUse = m_frameNumber;
	d->basePtr = basePtr;
	d->width = width;
	const auto samples = Smooth(width); // two: one above the other; four: two rows of two
	uint32 stride = Align(width, 32) << (samples == SCE_GXM_MULTISAMPLE_4X);
	uint32 bytes = stride * TARGET_HEIGHT * 4 << (samples != SCE_GXM_MULTISAMPLE_NONE);
	void* mem = AllocTexture(bytes);
	if(!mem) return nullptr;
	d->mem = mem;
	memset(mem, 0, bytes);
	sceGxmDepthStencilSurfaceInit(&d->surface, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, stride, mem, nullptr);
	// the depth lives across scenes, as in GS memory
	sceGxmDepthStencilSurfaceSetForceLoadMode(&d->surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_ENABLED);
	sceGxmDepthStencilSurfaceSetForceStoreMode(&d->surface, SCE_GXM_DEPTH_STENCIL_FORCE_STORE_ENABLED);
	m_depths.push_back(d);
	return d;
}

void CGSH_Gxm::EndScene()
{
	if(m_shadows.open) CloseShadows();
	if(!m_inScene) return;
	g_hostSceneKind[(g_hostScenes + 1) % HOST_SCENES] = m_sceneTarget->basePtr >> 8 | m_sceneTarget->width / 64 << 24;
	SceGxmNotification done = {m_fenceAddress + 1, ++g_hostScenes};
	sceGxmEndScene(context, nullptr, &done);
	m_inScene = false;
	m_sceneTarget.reset();
	m_sceneDepth.reset();
}

uint32 g_hostDepthLoads[2]; // scenes that had to read the depth from before, and those that did not, for the log
bool CGSH_Gxm::BeginScene(const TargetPtr& target, const DepthPtr& depth, uint32 clearedRows)
{
	if(m_inScene && m_sceneTarget == target && m_sceneDepth == depth) return true;
	EndScene();
	auto rt = GetRenderTarget(target->width, TARGET_HEIGHT, Smooth(target->width));
	if(!rt) return false;
	// The first draw clears all of the depth: what was there before is not read (1 MB, 4 with four samples for a pixel)
	auto surface = depth ? depth->surface : m_noDepth;
	const bool skips = depth && clearedRows && clearedRows >= depth->rows;
	if(skips) sceGxmDepthStencilSurfaceSetForceLoadMode(&surface, SCE_GXM_DEPTH_STENCIL_FORCE_LOAD_DISABLED);
	if(depth) g_hostDepthLoads[skips]++;
	int r = sceGxmBeginScene(context, 0, rt, nullptr, nullptr, nullptr, &target->surface, &surface);
	if(r < 0)
	{
		HostLog("[GS] begin scene: %08X", r);
		return false;
	}
	m_told = {};
	m_inScene = true;
	m_sceneTarget = target;
	m_sceneDepth = depth;
	target->drawn = true;
	target->lastUse = m_frameNumber;
	m_stats.scenes++;
	sceGxmSetCullMode(context, SCE_GXM_CULL_NONE);
	sceGxmSetViewport(context, target->width * 0.5f, target->width * 0.5f, TARGET_HEIGHT * 0.5f, TARGET_HEIGHT * -0.5f, 0.0f, 1.0f);
	return true;
}

//--------------------------------------------------------------- the shadows of the buildings

// What the game does, once the city is drawn (GAME.INI: DISABLE_STENCIL_SHADOWS; options ombres), in a picture of 256x256:
//   1  the depths of the image, one pixel out of two each way, as colours, then copied to the depth buffer's place, then
//      turned over (0xFFFFFF - z): what is far is great
//   2  the volumes that the boxes of the buildings keep from the light: each face behind what is seen adds 1 or 255 to the
//      pixel, without a limit (COLCLAMP = 0). A pixel that is not at zero in the end is inside of a volume.
//   3  not zero -> 0x80 in the alpha (TEXA.AEM), then in all the channels (alpha looked at as the index of a palette), four
//      draws of the picture on itself that soften it, the green copied to the alpha (as 16 bits, see g_hostShuffle)
//   4  the image gets darker by that alpha
// Here the volumes go to the stencil buffer of the GPU, which counts without drawing anything: one scene that never leaves the
// GPU's own memory, one for the softening, and nothing comes back to the CPU. 1 and 3 are not done as the game asks them.
static constexpr uint32 SHADOW_SIZE = 256;
static constexpr uint32 VOLUMES_MOST = CGSHandler::VERTEX_AREA_SIZE * sizeof(CGSHandler::GPU_VERTEX) / sizeof(CGSHandler::VOLUME_VERTEX); // vertices of one draw: a whole area

void CGSH_Gxm::InitShadows()
{
	auto& s = m_shadows;
	s.depthFs = LoadShader("shadow_depth_fs", SHADOW_DEPTH_FS, true), s.maskFs = LoadShader("shadow_mask_fs", SHADOW_MASK_FS, true), s.softFs = LoadShader("shadow_soft_fs", SHADOW_SOFT_FS, true);
	s.moreVs = LoadShader("shadow_more_vs", SHADOW_MORE_VS, false), s.lessVs = LoadShader("shadow_less_vs", SHADOW_LESS_VS, false), s.volumeVs = LoadShader("shadow_volume_vs", SHADOW_VOLUME_VS, false);
	if(!s.depthFs.program || !s.maskFs.program || !s.softFs.program || !s.moreVs.program || !s.lessVs.program || !s.volumeVs.program) return;
	int r = 0;
	for(auto [shader, out] : {std::make_pair(&s.moreVs, &s.more), std::make_pair(&s.lessVs, &s.less)})
	{
		static const struct { const char* name; uint16 offset; uint8 format, count; } layout[3] = {
		    {"aPos", 0, SCE_GXM_ATTRIBUTE_FORMAT_F32, 3}, {"aDepth", 8, SCE_GXM_ATTRIBUTE_FORMAT_F32, 1}, {"aCol", 12, SCE_GXM_ATTRIBUTE_FORMAT_U8N, 4}};
		SceGxmVertexAttribute attributes[3] = {};
		uint32 count = 0;
		for(auto& l : layout)
		{
			auto param = sceGxmProgramFindParameterByName(shader->program, l.name);
			if(!param) continue;
			auto& a = attributes[count++];
			a.offset = l.offset, a.format = l.format, a.componentCount = l.count, a.regIndex = sceGxmProgramParameterGetResourceIndex(param);
		}
		SceGxmVertexStream stream = {sizeof(VTX), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
		if(r >= 0) r = sceGxmShaderPatcherCreateVertexProgram(patcher, shader->id, attributes, count, &stream, 1, out);
	}
	{
		SceGxmVertexAttribute attributes[2] = {};
		attributes[0].offset = 0, attributes[0].format = SCE_GXM_ATTRIBUTE_FORMAT_U16, attributes[0].componentCount = 2;
		attributes[1].offset = 4, attributes[1].format = SCE_GXM_ATTRIBUTE_FORMAT_F32, attributes[1].componentCount = 1;
		for(int i = 0; i < 2; i++)
		{
			auto param = sceGxmProgramFindParameterByName(s.volumeVs.program, i ? "aDepth" : "aPos");
			if(!param) return;
			attributes[i].regIndex = sceGxmProgramParameterGetResourceIndex(param);
		}
		SceGxmVertexStream stream = {sizeof(VOLUME_VERTEX), SCE_GXM_INDEX_SOURCE_INDEX_16BIT};
		if(r >= 0) r = sceGxmShaderPatcherCreateVertexProgram(patcher, s.volumeVs.id, attributes, 2, &stream, 1, &s.volume);
		s.place.Find(s.volumeVs.program, "uPlace", 4);
	}
	auto make = [&](const SHADER& shader, const SHADER& vertices, SceGxmFragmentProgram** out) {
		if(r >= 0) r = sceGxmShaderPatcherCreateFragmentProgram(patcher, shader.id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, nullptr, vertices.program, out);
	};
	make(s.depthFs, m_presentVs, &s.depth), make(s.maskFs, m_presentVs, &s.mask), make(s.softFs, m_presentVs, &s.soft), make(s.maskFs, s.moreVs, &s.none);

	const uint32 pixels = SHADOW_SIZE * SHADOW_SIZE;
	void* depth = vram.Alloc(pixels * 4, 4096);
	void* stencil = vram.Alloc(pixels, 4096);
	for(auto& p : s.pixels) p = vram.Alloc(pixels * 4, 256);
	s.corners = static_cast<uint8*>(shared.Alloc(4 * 4 * sizeof(VTX) + 6 * sizeof(uint16), 256));
	s.order = static_cast<uint16*>(vram.Alloc(VOLUMES_MOST * 2, 256));
	if(!depth || !stencil || !s.pixels[0] || !s.pixels[1] || !s.corners || !s.order) r = -1;
	else for(uint32 i = 0; i < VOLUMES_MOST; i++) s.order[i] = static_cast<uint16>(i);
	if(r >= 0) r = sceGxmDepthStencilSurfaceInit(&s.surface, SCE_GXM_DEPTH_STENCIL_FORMAT_DF32_S8, SCE_GXM_DEPTH_STENCIL_SURFACE_TILED, SHADOW_SIZE, depth, stencil);
	for(int i = 0; i < 2 && r >= 0; i++)
	{
		auto& texture = i ? s.softTexture : s.maskTexture;
		r = sceGxmColorSurfaceInit(i ? &s.softSurface : &s.maskSurface, SCE_GXM_COLOR_FORMAT_A8B8G8R8, SCE_GXM_COLOR_SURFACE_LINEAR, SCE_GXM_COLOR_SURFACE_SCALE_NONE,
		                           SCE_GXM_OUTPUT_REGISTER_SIZE_32BIT, SHADOW_SIZE, SHADOW_SIZE, SHADOW_SIZE, s.pixels[i]);
		if(r >= 0) r = sceGxmTextureInitLinear(&texture, s.pixels[i], SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, SHADOW_SIZE, SHADOW_SIZE, 0);
		sceGxmTextureSetUAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP), sceGxmTextureSetVAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP);
		sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR), sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
	}
	if(r < 0)
	{
		HostLog("[GS] no shadows: %08X", r);
		return;
	}
	// The squares: 0 to 2 for the depths, that have one, two or four samples for a pixel: the first sample of each pixel out of two each way
	static const float place[4][2] = {{0.25f, 0.25f}, {0.25f, 0.125f}, {0.125f, 0.125f}, {0.5f, 0.5f}};
	for(int n = 0; n < 4; n++)
		for(int i = 0; i < 4; i++)
		{
			const float u = i & 1, v = i >> 1;
			const VTX corner = {u * 2 - 1, 1 - v * 2, 0, 0, u + (place[n][0] - 0.5f) / SHADOW_SIZE, v + (place[n][1] - 0.5f) / SHADOW_SIZE, 1, 0};
			memcpy(s.corners + (n * 4 + i) * sizeof(VTX), &corner, sizeof(corner));
		}
	static const uint16 two[6] = {0, 1, 2, 2, 1, 3};
	memcpy(s.corners + 16 * sizeof(VTX), two, sizeof(two));
	s.ready = true;
}

void CGSH_Gxm::ShadowQuad(uint32 corners, SceGxmFragmentProgram* program, const SceGxmTexture* texture)
{
	auto& s = m_shadows;
	sceGxmSetVertexProgram(context, m_presentVertexProgram);
	sceGxmSetFragmentProgram(context, program);
	sceGxmSetVertexStream(context, 0, s.corners + corners * 4 * sizeof(VTX));
	if(texture) sceGxmSetFragmentTexture(context, 0, texture);
	const int r = sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, s.corners + 16 * sizeof(VTX), 6);
	if(r < 0) HostLog("[GS] shadows: %08X", r);
	m_stats.draws++;
}

// the scene of the volumes, with the depths of the image in its own depth buffer
bool CGSH_Gxm::OpenShadows()
{
	auto& s = m_shadows;
	if(s.open) return true;
	DepthPtr depth;
	for(auto& d : m_depths)
		if(d->basePtr == s.from && d->width == SHADOW_SIZE * 2 && d->usedAt) depth = d;
	if(!depth) return false;
	EndScene();
	const auto samples = Smooth(depth->width);
	const uint32 across = depth->width << (samples == SCE_GXM_MULTISAMPLE_4X), down = TARGET_HEIGHT << (samples != SCE_GXM_MULTISAMPLE_NONE);
	SceGxmTexture depths;
	auto rt = GetRenderTarget(SHADOW_SIZE, SHADOW_SIZE, SCE_GXM_MULTISAMPLE_NONE);
	int r = rt ? sceGxmTextureInitTiled(&depths, depth->Memory(), SCE_GXM_TEXTURE_FORMAT_F32_R, across, down, 0) : -1;
	if(r >= 0) r = sceGxmBeginScene(context, 0, rt, nullptr, nullptr, nullptr, &s.maskSurface, &s.surface);
	if(r < 0)
	{
		HostLog("[GS] shadows' scene: %08X", r);
		return s.ready = false;
	}
	depth->lastUse = m_frameNumber;
	sceGxmTextureSetUAddrMode(&depths, SCE_GXM_TEXTURE_ADDR_CLAMP), sceGxmTextureSetVAddrMode(&depths, SCE_GXM_TEXTURE_ADDR_CLAMP);
	sceGxmTextureSetMagFilter(&depths, SCE_GXM_TEXTURE_FILTER_POINT), sceGxmTextureSetMinFilter(&depths, SCE_GXM_TEXTURE_FILTER_POINT);
	s.open = true;
	m_stats.scenes++;
	sceGxmSetCullMode(context, SCE_GXM_CULL_NONE);
	sceGxmSetViewport(context, SHADOW_SIZE * 0.5f, SHADOW_SIZE * 0.5f, SHADOW_SIZE * 0.5f, SHADOW_SIZE * -0.5f, 0.0f, 1.0f);
	sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, SHADOW_SIZE - 1, SHADOW_SIZE - 1);
	sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_ALWAYS);
	sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_ENABLED);
	sceGxmSetFrontStencilRef(context, 0);
	sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_ZERO, SCE_GXM_STENCIL_OP_ZERO, 0xFF, 0xFF);
	ShadowQuad(samples == SCE_GXM_MULTISAMPLE_4X ? 2 : samples == SCE_GXM_MULTISAMPLE_2X ? 1 : 0, s.depth, &depths);
	return true;
}

// what the volumes counted becomes the picture that darkens the image
void CGSH_Gxm::CloseShadows()
{
	auto& s = m_shadows;
	if(!s.open) return;
	s.open = false;
	sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_ALWAYS);
	sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED);
	sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_NOT_EQUAL, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
	ShadowQuad(3, s.mask, nullptr);
	auto end = [&]() {
		sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, 0xFF, 0xFF);
		g_hostSceneKind[(g_hostScenes + 1) % HOST_SCENES] = s.base >> 8 | SHADOW_SIZE / 64 << 24;
		SceGxmNotification done = {m_fenceAddress + 1, ++g_hostScenes};
		sceGxmEndScene(context, nullptr, &done);
	};
	end();
	const int r = sceGxmBeginScene(context, 0, GetRenderTarget(SHADOW_SIZE, SHADOW_SIZE, SCE_GXM_MULTISAMPLE_NONE), nullptr, nullptr, nullptr, &s.softSurface, &m_noDepth);
	if(r < 0)
	{
		HostLog("[GS] shadows' second scene: %08X", r);
		s.ready = false;
		return;
	}
	m_stats.scenes++;
	sceGxmSetCullMode(context, SCE_GXM_CULL_NONE);
	sceGxmSetViewport(context, SHADOW_SIZE * 0.5f, SHADOW_SIZE * 0.5f, SHADOW_SIZE * 0.5f, SHADOW_SIZE * -0.5f, 0.0f, 1.0f);
	sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, SHADOW_SIZE - 1, SHADOW_SIZE - 1);
	sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_ALWAYS);
	sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED);
	ShadowQuad(3, s.soft, &s.maskTexture);
	end();
	s.any = true;
}

// The volumes of the native program, that turn one way or the other: the GPU counts both at once. Which way it takes for the front does
// not matter: a count and its opposite are both zero, or none is.
void CGSH_Gxm::ShadowVolumes(uint32 vertices)
{
	auto& s = m_shadows;
	s.stage = SHADOWS::VOLUMES;
	if(!s.ready || !OpenShadows()) return;
	sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_GREATER_EQUAL), sceGxmSetBackDepthFunc(context, SCE_GXM_DEPTH_FUNC_GREATER_EQUAL);
	sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED), sceGxmSetBackDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED);
	sceGxmSetFrontFragmentProgramEnable(context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED), sceGxmSetBackFragmentProgramEnable(context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
	sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_INCR_WRAP, 0xFF, 0xFF);
	sceGxmSetBackStencilFunc(context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_DECR_WRAP, 0xFF, 0xFF);
	sceGxmSetTwoSidedEnable(context, SCE_GXM_TWO_SIDED_ENABLED);
	sceGxmSetVertexProgram(context, s.volume);
	sceGxmSetFragmentProgram(context, s.none);
	sceGxmSetVertexStream(context, 0, m_batchFrom);
	void* buffer = nullptr;
	int r = sceGxmReserveVertexDefaultUniformBuffer(context, &buffer);
	if(r >= 0)
	{
		alignas(16) const float place[4] = {m_batchOffsetX * 0.0078125f + 0.998046875f, m_batchOffsetY * 0.0078125f + 0.998046875f, 0, 0};
		s.place.Set(static_cast<float*>(buffer), place, 4);
		r = sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, s.order, vertices);
	}
	if(r < 0) HostLog("[GS] volumes: %08X", r);
	sceGxmSetTwoSidedEnable(context, SCE_GXM_TWO_SIDED_DISABLED);
	sceGxmSetFrontFragmentProgramEnable(context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED), sceGxmSetBackFragmentProgramEnable(context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
	m_stats.draws++;
}

// true: this batch is one of the game's passes, and it is done
bool CGSH_Gxm::ShadowPass(uint32 firstVertex, uint32 firstIndex, uint32 indices)
{
	auto& s = m_shadows;
	auto frame = make_convertible<FRAME>(m_state.frame);
	auto prim = make_convertible<PRMODE>(m_state.prim);
	auto tex0 = make_convertible<TEX0>(m_state.tex0);
	const uint32 base = frame.GetBasePtr();
	const bool small = frame.GetWidth() == SHADOW_SIZE;
	if(frame.nPsm == PSMZ24)
	{
		if(small && prim.nTexture && tex0.nPsm == PSMZ24 && tex0.GetBufWidth() == SHADOW_SIZE * 2)
		{
			CloseShadows();
			s.stage = SHADOWS::DEPTHS, s.from = tex0.GetBufPtr(), s.base = base, s.any = false;
			return true;
		}
		if(s.stage == SHADOWS::DEPTHS && small && base == s.from) return true;
	}
	else if(s.stage && small && base == s.base)
	{
		if(prim.nTexture)
		{
			if(tex0.GetBufPtr() == s.base && s.stage < SHADOWS::APPLY)
			{
				CloseShadows();
				s.stage = SHADOWS::MASK;
				return true;
			}
		}
		else if(!prim.nAlpha)
		{
			if(s.stage == SHADOWS::DEPTHS) return true; // the picture is cleared
		}
		else if(frame.nPsm == PSMCT24 && s.stage < SHADOWS::MASK)
		{
			s.stage = SHADOWS::VOLUMES;
			if(!s.ready || !OpenShadows()) return true;
			auto& data = m_frames[m_frameNumber % FRAMES];
			sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_GREATER_EQUAL);
			sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED);
			sceGxmSetVertexStream(context, 0, data.vertices + firstVertex);
			sceGxmSetFrontFragmentProgramEnable(context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
			for(int less = 0; less < 2; less++)
			{
				sceGxmSetVertexProgram(context, less ? s.less : s.more);
				sceGxmSetFragmentProgram(context, s.none);
				sceGxmSetFrontStencilFunc(context, SCE_GXM_STENCIL_FUNC_ALWAYS, SCE_GXM_STENCIL_OP_KEEP, SCE_GXM_STENCIL_OP_KEEP, less ? SCE_GXM_STENCIL_OP_DECR_WRAP : SCE_GXM_STENCIL_OP_INCR_WRAP, 0xFF, 0xFF);
				const int r = sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, data.indices + firstIndex / 2, indices);
				if(r < 0) HostLog("[GS] volumes: %08X", r);
				m_stats.draws++;
			}
			sceGxmSetFrontFragmentProgramEnable(context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
			return true;
		}
	}
	else if(s.stage >= SHADOWS::MASK && prim.nTexture && tex0.GetBufPtr() == s.base && tex0.nPsm == PSMCT32 && tex0.GetWidth() == SHADOW_SIZE && frame.GetWidth() == SHADOW_SIZE * 2)
	{
		s.stage = SHADOWS::APPLY;
		return !s.any; // no volume: the image stays as it is
	}
	CloseShadows();
	s.stage = SHADOWS::NONE;
	return false;
}

//--------------------------------------------------------------- textures

void* CGSH_Gxm::AllocTexture(uint32 bytes)
{
	void* p = vram.Alloc(bytes, 256);
	if(!p)
	{
		CollectGarbage(true);
		p = vram.Alloc(bytes, 256);
	}
	if(!p)
	{
		m_textures.Flush(); // everything is decoded again from GS memory
		m_contents.ForEach([](auto& c) { c->handle.reset(); });
		CollectGarbage(true);
		p = vram.Alloc(bytes, 256);
		HostLog("[GS] video memory full: texture cache emptied (%u bytes %s)", bytes, p ? "ok" : "FAILED");
	}
	return p;
}

void CGSH_Gxm::DecodeTexture(const TEX0& tex0, uint8* dst, uint32 stride, uint32 x0, uint32 y0, uint32 w, uint32 h)
{
	uint32 ptr = tex0.GetBufPtr(), bw = tex0.nBufWidth;
	auto each = [&](auto& indexor, auto convert, auto* out) {
		for(uint32 y = y0; y < y0 + h; y++)
		{
			auto row = reinterpret_cast<decltype(out)>(dst + y * stride);
			for(uint32 x = x0; x < x0 + w; x++) row[x] = convert(indexor.GetPixel(x, y));
		}
	};
	CGsPixelFormats::CPixelIndexorPSMCT32 i32(m_pRAM, ptr, bw);
	auto from16 = [](uint32 c) -> uint32 { return (c & 0x1F) << 3 | (c & 0x3E0) << 6 | (c & 0x7C00) << 9 | (c & 0x8000 ? 0x80000000 : 0); };
	switch(tex0.nPsm)
	{
	case PSMT8:
		GsSwizzle::Decode<GsSwizzle::T8>(m_pRAM, ptr, bw, dst, stride, x0, y0, w, h);
		break;
	case PSMT4:
		GsSwizzle::Decode<GsSwizzle::T4>(m_pRAM, ptr, bw, dst, stride, x0, y0, w, h);
		break;
	case PSMT8H:
		each(i32, [](uint32 c) { return static_cast<uint8>(c >> 24); }, static_cast<uint8*>(nullptr));
		break;
	case PSMT4HL:
		each(i32, [](uint32 c) { return static_cast<uint8>(c >> 24 & 15); }, static_cast<uint8*>(nullptr));
		break;
	case PSMT4HH:
		each(i32, [](uint32 c) { return static_cast<uint8>(c >> 28); }, static_cast<uint8*>(nullptr));
		break;
	case PSMCT16:
	{
		CGsPixelFormats::CPixelIndexorPSMCT16 i(m_pRAM, ptr, bw);
		each(i, from16, static_cast<uint32*>(nullptr));
		break;
	}
	case PSMCT16S:
	{
		CGsPixelFormats::CPixelIndexorPSMCT16S i(m_pRAM, ptr, bw);
		each(i, from16, static_cast<uint32*>(nullptr));
		break;
	}
	default:
		GsSwizzle::Decode<GsSwizzle::C32>(m_pRAM, ptr, bw, dst, stride, x0, y0, w, h);
		break;
	}
}

static void TraceTexture(const char* what, const CGSHandler::TEX0& tex0, const void* data, uint32 size)
{
	uint32 h = 0x811C9DC5;
	for(uint32 i = 0; i < size; i++) h = (h ^ static_cast<const uint8*>(data)[i]) * 0x01000193;
	uint64 v;
	memcpy(&v, &tex0, 8);
	HostLog("[TRACE] %s %08X%08X %08X", what, static_cast<unsigned>(v >> 32), static_cast<unsigned>(v), static_cast<unsigned>(h));
}

void* CGSH_Gxm::GetPalette(const TEX0& tex0)
{
	auto colors = GetColors(tex0);
	if(!colors->slot)
	{
		auto& rooms = m_paletteRooms[colors->count > 16];
		const auto isThere = [&]() { return !rooms.empty() && (!rooms.front().lastUse || rooms.front().lastUse + FRAMES < m_frameNumber); }; // the GPU has read it
		for(uint32 age : {60, FRAMES + 1})
		{
			if(isThere()) break;
			m_stats.palettesOut++;
			m_colorsFrom.clear();
			m_colors.RemoveIf([&](auto& c) { return c->lastUse + age < m_frameNumber; });
		}
		if(!isThere()) return nullptr;
		colors->slot = rooms.front().at, colors->home = &rooms;
		rooms.pop_front();
		memcpy(colors->slot, colors->entries.data(), colors->count * 4);
		m_stats.palettesSent++;
	}
	colors->slotUse = colors->lastUse = m_frameNumber;
	if(g_hostTrace) TraceTexture("palette", tex0, colors->entries.data(), colors->count * 4);
	return colors->slot;
}

//--------------------------------------------------------------- the palette buffer

static uint64 HashContent(const uint8* data, uint32 bytes, uint16* parts = nullptr);

void CGSH_Gxm::ForgetPalettes()
{
	m_lastLoad = LOAD();
	m_loads.clear();
	for(auto& seen : m_seenPalettes) seen = SEEN_PALETTE();
}

// the loads that were only noted, to the buffer
void CGSH_Gxm::ApplyLoads()
{
	for(auto& load : m_loads)
	{
		const uint32 cpsm = load.kind >> 1 & 15, first = (load.kind >> 5) * 16;
		const uint32* from = load.colors->entries.data();
		if(cpsm == PSMCT32 || cpsm == PSMCT24)
		{
			uint16* to = m_pCLUT + (first & 0xFF);
			for(uint32 i = 0; i < load.colors->count; i += 8) // 16 or 256
			{
				const uint32x4_t c0 = vld1q_u32(from + i), c1 = vld1q_u32(from + i + 4);
				vst1q_u16(to + i, vcombine_u16(vmovn_u32(c0), vmovn_u32(c1)));
				vst1q_u16(to + i + 0x100, vcombine_u16(vshrn_n_u32(c0, 16), vshrn_n_u32(c1, 16)));
			}
		}
		else
		{
			uint16* to = m_pCLUT + first;
			for(uint32 i = 0; i < load.colors->count; i++) to[i] = (from[i] >> 3 & 0x1F) | (from[i] >> 6 & 0x3E0) | (from[i] >> 9 & 0x7C00) | (from[i] >> 16 & 0x8000);
		}
	}
	m_loads.clear();
}

// the palette of this format in the buffer, as an object of its own for each content
CGSH_Gxm::ColorsPtr CGSH_Gxm::ShareColors(const TEX0& tex0)
{
	alignas(16) std::array<uint32, 256> entries;
	MakeLinearCLUT(tex0, entries);
	if(tex0.nCPSM == PSMCT24) // these have no alpha, and the game never asks for it: not what a texture has left there
		for(uint32 i = 0; i < 256; i += 4) vst1q_u32(entries.data() + i, vorrq_u32(vbicq_u32(vld1q_u32(entries.data() + i), vdupq_n_u32(0xFF000000)), vdupq_n_u32(0x80000000)));
	const uint32 count = CGsPixelFormats::IsPsmIDTEX4(tex0.nPsm) ? 16 : 256;
	const uint64 hash = HashContent(reinterpret_cast<const uint8*>(entries.data()), count * 4) ^ count;
	auto& colors = m_colors[hash];
	if(!colors)
	{
		colors = MakeLocal<COLORS>();
		colors->entries = entries, colors->hash = hash, colors->count = count;
	}
	colors->lastUse = m_frameNumber;
	return colors;
}

CGSH_Gxm::ColorsPtr CGSH_Gxm::GetColors(const TEX0& tex0)
{
	if(m_lastLoad.colors && m_lastLoad.kind == PaletteKind(tex0)) return m_lastLoad.colors;
	ApplyLoads();
	return ShareColors(tex0);
}

void CGSH_Gxm::SyncCLUT(const TEX0& tex0)
{
	const bool wide = IsPalette8(tex0.nPsm);
	if(!tex0.nCLD) return;
	m_stats.paletteLoads++;
	if(!g_hostPalettes || tex0.nCSM || !CGsPixelFormats::IsPsmIDTEX(tex0.nPsm) || (wide && tex0.nCSA))
	{
		// the palette may be read from GS memory: up to four blocks, or rows of a picture (CSM2)
		m_stats.paletteReads++;
		ProcessClutTransfer(0, 0);
		ApplyLoads();
		m_lastLoad = LOAD();
		TouchRange(tex0.GetCLUTPtr(), tex0.nCSM ? 0x10000 : 0x400, READ);
		CGSHandler::SyncCLUT(tex0);
		return;
	}
	if(!ProcessCLD(tex0)) return;
	const uint32 kind = PaletteKind(tex0), block = tex0.nCBP % BLOCKS, key = block | kind << 14, blocks = wide ? 4 : 1;
	auto& seen = m_seenPalettes[(key * 0x9E3779B1u) >> 22];
	bool known = seen.key == key;
	for(uint32 i = 0; i < blocks; i++) known = known && seen.versions[i] == m_versions[(block + i) % BLOCKS];
	// sent again, or something else there: of an upload, its content tells
	uint64 content = 0;
	if(!known)
	{
		for(uint32 i = 0; i < blocks; i++)
		{
			const uint32 b = (block + i) % BLOCKS, record = m_owner[b];
			if(!record || m_records[record].colors || !m_records[record].whole) { content = 0; break; }
			auto& c = *m_records[record].content;
			if(c.psm == PSMCT24 && tex0.nCPSM != PSMCT24) { content = 0; break; } // the rest is in GS memory
			content = (content ^ c.hash ^ (static_cast<uint64>(c.psm) << 40 | static_cast<uint64>(c.w) << 20 | m_place[b])) * 0x9E3779B97F4A7C15ull;
			content ^= content >> 29;
		}
		if(content) content = (content ^ kind) | 1;
		if(auto from = content ? m_colorsFrom.Find(content) : nullptr)
		{
			known = true;
			seen.key = key, seen.colors = *from;
			for(uint32 i = 0; i < blocks; i++) seen.versions[i] = m_versions[(block + i) % BLOCKS];
		}
	}
	if(!known)
	{
		m_stats.paletteReads++;
		ProcessClutTransfer(0, 0); // the batch being built uses the one before
		ApplyLoads();
		TouchRange(block * 256, blocks * 256, READ);
		if(wide) ReadCLUT8(tex0);
		else ReadCLUT4(tex0);
		seen.key = key, seen.colors = ShareColors(tex0);
		for(uint32 i = 0; i < blocks; i++) seen.versions[i] = m_versions[(block + i) % BLOCKS];
		m_lastLoad.kind = kind, m_lastLoad.colors = seen.colors;
		if(content) m_colorsFrom[content] = seen.colors;
		return;
	}
	if(m_lastLoad.kind == kind && m_lastLoad.colors == seen.colors) return;
	ProcessClutTransfer(0, 0);
	seen.colors->lastUse = m_frameNumber;
	m_lastLoad.kind = kind, m_lastLoad.colors = seen.colors;
	// what this load covers is not worth keeping
	const bool all = wide && (tex0.nCPSM == PSMCT32 || tex0.nCPSM == PSMCT24);
	m_loads.erase(std::remove_if(m_loads.begin(), m_loads.end(), [&](const LOAD& load) { return all || load.kind == kind; }), m_loads.end());
	m_loads.push_back(m_lastLoad);
}

bool CGSH_Gxm::SetupTexture(const TEX0& tex0, SceGxmTexture& texture, float scale[2])
{
	HOST_ZONE zone(HOST_GS, GS_TEXTURE);
	scale[0] = scale[1] = 1;
	uint32 width = std::min<uint32>(tex0.GetWidth(), TEX0_MAX_TEXTURE_SIZE);
	uint32 height = std::min<uint32>(tex0.GetHeight(), TEX0_MAX_TEXTURE_SIZE);
	bool indexed = CGsPixelFormats::IsPsmIDTEX(tex0.nPsm);

	if(!indexed)
	{
		if(auto target = FindTarget(tex0.GetBufPtr(), tex0.GetBufWidth(), tex0.nPsm, false); target && target->drawn)
		{
			if(target == m_sceneTarget) EndScene(); // reads what was just drawn
			RefreshTarget(target, height);
			target->lastUse = m_frameNumber;
			texture = target->texture;
			scale[0] = static_cast<float>(width) / target->width;
			scale[1] = static_cast<float>(height) / TARGET_HEIGHT;
			return true;
		}
	}

	if(g_hostConversions) SetupConverted(tex0, width, height);
	if(SetupContent(tex0, width, height, texture)) return !indexed || SetPalette(tex0, texture);

	auto entry = m_textures.Search(tex0);
	uint32 stride = indexed ? Align(width, 8) : Align(width, 8) * 4;
	if(!entry)
	{
		entry = m_textures.Insert(tex0);
		entry->area.Invalidate(0, RAMSIZE);
	}
	if(!entry->handle || entry->area.HasDirtyPages())
	{
		TouchPixels(tex0.nPsm, tex0.GetBufPtr(), tex0.nBufWidth, 0, 0, width, height, false);
		// The GPU may still read the old texels: new ones go to new memory
		// unless it is done with them
		bool inUse = entry->handle && entry->handle->lastUse > *m_fenceAddress;
		bool whole = !entry->handle || inUse;
		if(whole)
		{
			void* mem = AllocTexture(stride * height);
			if(!mem) return false;
			entry = m_textures.Search(tex0); // AllocTexture may have emptied the cache
			if(!entry) entry = m_textures.Insert(tex0);
			auto storage = MakeLocal<STORAGE>();
			storage->owner = this;
			storage->data = mem;
			entry->handle = storage;
		}
		auto data = static_cast<uint8*>(entry->handle->data);
		if(whole)
		{
			DecodeTexture(tex0, data, stride, 0, 0, width, height);
			m_stats.texBytes += stride * height;
		}
		else
		{
			auto page = CGsPixelFormats::GetPsmPageSize(tex0.nPsm);
			while(entry->area.HasDirtyPages())
			{
				auto rect = entry->area.GetDirtyPageRect();
				entry->area.ClearDirtyPages(rect);
				uint32 x = rect.x * page.first, y = rect.y * page.second;
				if(x >= width || y >= height) continue;
				uint32 w = std::min(rect.width * page.first, width - x), h = std::min(rect.height * page.second, height - y);
				DecodeTexture(tex0, data, stride, x, y, w, h);
				m_stats.texBytes += w * h * (indexed ? 1 : 4);
			}
		}
		entry->area.ClearDirtyPages();
		m_stats.texUploads++;
		if(g_hostTrace) TraceTexture(whole ? "texels" : "texels-part", tex0, data, stride * height);
	}
	entry->handle->lastUse = m_frameNumber;
	int r = sceGxmTextureInitLinear(&texture, entry->handle->data,
	                                indexed ? SCE_GXM_TEXTURE_FORMAT_P8_ABGR : SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, width, height, 0);
	if(r < 0)
	{
		HostLog("[GS] texture %ux%u psm %02X: %08X", width, height, static_cast<unsigned>(tex0.nPsm), r);
		return false;
	}
	return !indexed || SetPalette(tex0, texture);
}

bool CGSH_Gxm::SetPalette(const TEX0& tex0, SceGxmTexture& texture)
{
	void* palette = GetPalette(tex0);
	if(palette) sceGxmTextureSetPalette(&texture, palette);
	return palette != nullptr;
}

//--------------------------------------------------------------- uploads by content

// f(number of the block) for the blocks of a rectangle; false: not a layout of GsSwizzle
template <typename F, typename FUNCTION>
static void EachBlock(uint32 ptr, uint32 bw, uint32 x, uint32 y, uint32 w, uint32 h, FUNCTION&& f)
{
	typedef typename F::Storage S;
	constexpr uint32 ACROSS = static_cast<uint32>(S::PAGEWIDTH) / F::BW, DOWN = static_cast<uint32>(S::PAGEHEIGHT) / F::BH, PAGE = CGsPixelFormats::PAGESIZE / 256;
	const uint32 start = ptr / 256, first = x / F::BW, last = (x + w - 1) / F::BW;
	for(uint32 by = y / F::BH; by <= (y + h - 1) / F::BH; by++)
	{
		const int* row = S::m_nBlockSwizzleTable[by % DOWN];
		const uint32 page = start + (by / DOWN * (bw * 64) / static_cast<uint32>(S::PAGEWIDTH)) * PAGE;
		for(uint32 bx = first; bx <= last; bx++) f((page + bx / ACROSS * PAGE + row[bx % ACROSS]) % (CGSHandler::RAMSIZE / 256));
	}
}
template <typename FUNCTION>
static bool EachBlock(uint32 psm, uint32 ptr, uint32 bw, uint32 x, uint32 y, uint32 w, uint32 h, FUNCTION&& f)
{
	if(!w || !h || !bw || x + w > 2048 || y + h > 2048) return false;
	switch(psm)
	{
	case CGSHandler::PSMT8: return EachBlock<GsSwizzle::T8>(ptr, bw, x, y, w, h, f), true;
	case CGSHandler::PSMT4: return EachBlock<GsSwizzle::T4>(ptr, bw, x, y, w, h, f), true;
	case CGSHandler::PSMCT32:
	case CGSHandler::PSMCT24:
	case CGSHandler::PSMT8H:
	case CGSHandler::PSMT4HL:
	case CGSHandler::PSMT4HH: return EachBlock<GsSwizzle::C32>(ptr, bw, x, y, w, h, f), true;
	}
	return false;
}

// A block of a conversion: 8 x 8 texels of 32 bits from a quarter of a block of 16 x 16 of 8 bits
static void ConvertTexels(const uint8* src, uint32 quarter, const uint32* clut, uint8* to)
{
	typedef GsSwizzle::T8 T8;
	typedef GsSwizzle::C32 C32;
	// from a word of the target's block to its byte in the texture's block, for the four quarters of the latter
	static const auto places = []() {
		std::array<std::array<uint8, 64>, 4> result;
		for(uint32 q = 0; q < 4; q++)
			for(uint32 i = 0; i < 64; i++)
				result[q][GsSwizzle::Row<C32>(i / 8)[i % 8] / 4] = static_cast<uint8>(GsSwizzle::Row<T8>((q >> 1) * 8 + i / 8)[(q & 1) * 8 + i % 8]);
		return result;
	}();
	const uint8* place = places[quarter].data();
	auto dst = reinterpret_cast<uint32*>(to);
	alignas(16) uint32 texels[64]; // the two blocks may be the same one
	for(uint32 i = 0; i < 64; i += 4)
	{
		uint32 t0 = clut[src[place[i]]], t1 = clut[src[place[i + 1]]], t2 = clut[src[place[i + 2]]], t3 = clut[src[place[i + 3]]];
		texels[i] = t0, texels[i + 1] = t1, texels[i + 2] = t2, texels[i + 3] = t3;
	}
	for(uint32 i = 0; i < 64; i += 8)
	{
		uint32x4_t w0 = vld1q_u32(texels + i), w1 = vld1q_u32(texels + i + 4);
		vst1q_u32(dst + i, w0), vst1q_u32(dst + i + 4, w1);
	}
}

// a block of an upload, as in GS memory
void CGSH_Gxm::ContentBlock(const CONTENT& c, uint32 place, uint8* to)
{
	auto load = [&](auto format, uint32 bits) {
		typedef decltype(format) F;
		uint32 across = c.w / F::BW, px = place % across * F::BW, py = place / across * F::BH;
		F::Write(to, c.data.get() + (py * c.w + px) * bits / 8, c.w * bits / 8, vdupq_n_u32(0));
	};
	switch(c.psm)
	{
	case PSMT8: load(GsSwizzle::T8(), 8); break;
	case PSMT4: load(GsSwizzle::T4(), 4); break;
	case PSMCT24:
	{
		typedef GsSwizzle::C32 F;
		alignas(16) uint32 pixels[64];
		const uint8* from = c.data.get() + (place / (c.w / F::BW) * F::BH * c.w + place % (c.w / F::BW) * F::BW) * 3;
		for(uint32 y = 0; y < 8; y++, from += (c.w - 8) * 3)
			for(uint32 x = 0; x < 8; x++, from += 3) pixels[y * 8 + x] = from[0] | from[1] << 8 | from[2] << 16;
		F::Write(to, reinterpret_cast<const uint8*>(pixels), 32, vdupq_n_u32(0));
		break;
	}
	default: load(GsSwizzle::C32(), 32); break;
	}
}

// one block to GS memory (a record that does not cover whole blocks: all of it)
void CGSH_Gxm::StoreBlock(uint32 block)
{
	auto& r = m_records[m_owner[block]];
	auto& c = *r.content;
	if(r.colors)
	{
		alignas(16) uint8 indices[256];
		ContentBlock(c, m_place[block] / 4, indices);
		ConvertTexels(indices, m_place[block] % 4, r.colors->entries.data(), m_pRAM + block * 256);
		m_unstored[block] = 0;
		m_unstoredCount--;
		m_stats.storedBytes += 256;
		return;
	}
	if(c.psm == PSMCT24) // whole; the high bytes stay
	{
		alignas(16) uint32 pixels[64];
		ContentBlock(c, m_place[block], reinterpret_cast<uint8*>(pixels));
		auto to = reinterpret_cast<uint32*>(m_pRAM + block * 256);
		for(uint32 i = 0; i < 64; i += 4) vst1q_u32(to + i, vbslq_u32(vdupq_n_u32(0xFF000000), vld1q_u32(to + i), vld1q_u32(pixels + i)));
		m_unstored[block] = 0;
		m_unstoredCount--;
		m_stats.storedBytes += 256;
		return;
	}
	auto store = [&](auto format, uint32 bits) {
		typedef decltype(format) F;
		if(r.whole)
		{
			uint32 across = c.w / F::BW, px = m_place[block] % across * F::BW, py = m_place[block] / across * F::BH;
			F::Write(m_pRAM + block * 256, c.data.get() + (py * c.w + px) * bits / 8, c.w * bits / 8, vdupq_n_u32(0));
			m_unstored[block] = 0;
			m_unstoredCount--;
			m_stats.storedBytes += 256;
			return;
		}
		uint32 rx = 0, ry = 0;
		GsSwizzle::Upload<F>(m_pRAM, r.ptr, r.bw, r.x, r.y, c.w, rx, ry, c.data.get(), c.w * c.h);
		m_stats.storedBytes += c.bytes;
		EachBlock<F>(r.ptr, r.bw, r.x, r.y, c.w, c.h, [&](uint32 b) { m_unstoredCount -= m_unstored[b], m_unstored[b] = 0; });
	};
	switch(c.psm)
	{
	case PSMT8: store(GsSwizzle::T8(), 8); break;
	case PSMT4: store(GsSwizzle::T4(), 4); break;
	default: store(GsSwizzle::C32(), 32); break;
	}
}

// the block is no longer this upload's
void CGSH_Gxm::Detach(uint32 block)
{
	uint32 record = m_owner[block];
	auto& r = m_records[record];
	m_owner[block] = 0;
	m_unstoredCount -= m_unstored[block], m_unstored[block] = 0;
	if(--r.owned) return;
	r.content->records--;
	r = RECORD();
	m_freeRecords.push_back(record);
}

// so many blocks are no longer this record's
inline void CGSH_Gxm::LoseBlocks(uint32 record, uint32 count)
{
	auto& r = m_records[record];
	if(r.owned -= count) return;
	r.content->records--;
	r = RECORD();
	m_freeRecords.push_back(record);
}

void CGSH_Gxm::Forget(uint32 record)
{
	auto r = m_records[record];
	EachBlock(r.content->psm, r.ptr, r.bw, r.x, r.y, r.content->w, r.content->h, [&](uint32 b) { if(m_owner[b] == record) Detach(b); });
}

void CGSH_Gxm::ForgetUploads()
{
	for(uint32 b = 0; b < BLOCKS; b++)
		if(m_owner[b]) Detach(b);
}

inline void CGSH_Gxm::TouchBlock(uint32 block, TOUCH touch)
{
	if(touch != READ) m_versions[block]++;
	uint32 record = m_owner[block];
	if(!record) return;
	bool alone = m_records[record].whole || m_records[record].owned == 1; // without other blocks that would lose something
	if(m_unstored[block] && (touch != REPLACE || !alone)) StoreBlock(block);
	if(touch == READ) return;
	if(alone) Detach(block);
	else Forget(record);
}

void CGSH_Gxm::TouchRange(uint32 address, uint32 size, TOUCH touch)
{
	if(touch == READ && !m_unstoredCount) return;
	for(uint32 b = address / 256, end = std::min<uint32>(b + BLOCKS, (address + size + 255) / 256); b < end; b++) TouchBlock(b % BLOCKS, touch);
}

// do these pixels fill the blocks they are in?
bool CGSH_Gxm::WholeBlocks(uint32 psm, uint32 x, uint32 y, uint32 w, uint32 h)
{
	switch(psm)
	{
	case PSMT8: return !((x | w) % GsSwizzle::T8::BW) && !((y | h) % GsSwizzle::T8::BH);
	case PSMT4: return !((x | w) % GsSwizzle::T4::BW) && !((y | h) % GsSwizzle::T4::BH);
	case PSMCT32: return !((x | w) % GsSwizzle::C32::BW) && !((y | h) % GsSwizzle::C32::BH);
	}
	return false;
}

// A palette. Where a texture was before, it is gone: what is left of it in the other rows of these blocks, or in the high
// bytes (24 bits), means nothing and is not stored for that.
bool CGSH_Gxm::IsPalette(uint32 psm, uint32 x, uint32 y, uint32 w, uint32 h)
{
	return (psm == PSMCT32 || psm == PSMCT24) && !x && !y && w == 16 && (h == 2 || h == 16);
}

// the pixels are about to be read from GS memory, or written there (replace: with the rest of their blocks)
void CGSH_Gxm::TouchPixels(uint32 psm, uint32 ptr, uint32 bw, uint32 x, uint32 y, uint32 w, uint32 h, bool write, bool replace)
{
	if((!write && !m_unstoredCount) || !w || !h) return;
	TOUCH touch = !write ? READ : replace || WholeBlocks(psm, x, y, w, h) ? REPLACE : WRITE;
	if(EachBlock(psm, ptr, bw, x, y, w, h, [&](uint32 b) { TouchBlock(b, touch); })) return;
	// other layouts: all the pages of these rows
	auto page = CGsPixelFormats::GetPsmPageSize(psm);
	uint32 across = std::max<uint32>(bw * 64, x + w) + page.first - 1;
	uint32 pages = across / page.first * ((y + h + page.second - 1) / page.second);
	TouchRange(ptr, std::min<uint32>(pages * CGsPixelFormats::PAGESIZE, RAMSIZE), write ? WRITE : READ);
}

// Key of a content: 16 chains of 32 bits, 64 bytes at a time (several times faster than XXH3 on the Cortex-A9).
// The lines of 64 bytes are dealt out in turn to a few parts, that can be looked at one by one later.
struct HASH_PART
{
	uint32x4_t h[4];

	void Start()
	{
		h[0] = vdupq_n_u32(0x811C9DC5), h[1] = vdupq_n_u32(0x85EBCA77), h[2] = vdupq_n_u32(0xC2B2AE3D), h[3] = vdupq_n_u32(0x27D4EB2F);
	}
	static uint32x4_t Mix(uint32x4_t a, uint32x4_t in)
	{
		return vmlaq_u32(in, vreinterpretq_u32_u16(vrev32q_u16(vreinterpretq_u16_u32(a))), vdupq_n_u32(0x9E3779B1));
	}
	void Add(int lane, const uint8* p)
	{
		h[lane] = Mix(h[lane], vld1q_u32(reinterpret_cast<const uint32*>(p)));
	}
	void AddLine(const uint8* p)
	{
		Add(0, p), Add(1, p + 16), Add(2, p + 32), Add(3, p + 48);
	}
	uint64 Value() const
	{
		alignas(16) uint32 state[16];
		for(int k = 0; k < 4; k++) vst1q_u32(state + k * 4, h[k]);
		return XXH3_64bits(state, sizeof(state));
	}
};

static constexpr uint32 MAX_HASH_PARTS = 16;
static uint32 HashParts(uint32 bytes)
{
	return bytes >= 8192 ? 16 : bytes >= 4096 ? 8 : bytes >= 2048 ? 4 : 1; // 8 lines at least in each one
}

static void HashTail(HASH_PART& part, const uint8* data, uint32 bytes)
{
	for(uint32 i = bytes & ~63; i < bytes; i += 16) part.Add(i / 16 & 3, data + i);
}

static uint64 HashContent(const uint8* data, uint32 bytes, uint16* parts)
{
	const uint32 count = HashParts(bytes);
	HASH_PART part[MAX_HASH_PARTS];
	for(uint32 k = 0; k < count; k++) part[k].Start();
	for(uint32 i = 0, k = 0; i + 64 <= bytes; i += 64, k = (k + 1) & (count - 1))
	{
		__builtin_prefetch(data + i + 256);
		__builtin_prefetch(data + i + 288);
		part[k].AddLine(data + i);
	}
	HashTail(part[0], data, bytes);
	if(parts)
		for(uint32 k = 0; k < count; k++) parts[k] = static_cast<uint16>(part[k].Value());
	for(uint32 k = 1; k < count; k++)
		for(int lane = 0; lane < 4; lane++) part[0].h[lane] = HASH_PART::Mix(part[0].h[lane], part[k].h[lane]);
	return part[0].Value();
}

static uint16 HashOnePart(const uint8* data, uint32 bytes, uint32 k)
{
	const uint32 step = HashParts(bytes) * 64;
	HASH_PART part;
	part.Start();
	for(uint32 i = k * 64; i + 64 <= bytes; i += step)
	{
		__builtin_prefetch(data + i + step * 2);
		__builtin_prefetch(data + i + step * 2 + 32);
		part.AddLine(data + i);
	}
	if(k == 0) HashTail(part, data, bytes);
	return static_cast<uint16>(part.Value());
}

// By the threads that send the images: the GS thread only has to look for the key.
// The game sends the same images again and again, hundreds in each picture, from the same places: once seen, only
// one part is looked at each time, another one the next time. Where something has changed, all is looked at for long.
uint64 CGSH_Gxm::HashImage(const void* data, uint32 length)
{
	if(length <= 1024 || length > 1024 * 1024) return 0; // palettes and the like
	auto bytes = static_cast<const uint8*>(data);
	const uint32 count = HashParts(length);
	if(count == 1) return HashContent(bytes, length);
	uint32 place = static_cast<uint32>(reinterpret_cast<uintptr_t>(data));
	auto& seen = m_seenImages[((place >> 4) * 0x9E3779B1u + length * 0x85EBCA77u) >> (32 - SEEN_BITS)];
	if(seen.busy.exchange(true, std::memory_order_acquire)) return HashContent(bytes, length);
	const bool same = seen.place == place && seen.length == length;
	uint64 hash;
	if(same && seen.suspect == 0 && HashOnePart(bytes, length, seen.next) == seen.parts[seen.next])
	{
		hash = seen.hash;
		seen.next = (seen.next + 1) & (count - 1);
#ifdef HASH_CHECK
		static std::atomic<uint32> looks, missed;
		looks++;
		if(HashContent(bytes, length) != hash) missed++, fprintf(stderr, "[HASH] missed: %08X, %u bytes, part %u\n", place, length, seen.next);
		if(looks % 20000 == 0) fprintf(stderr, "[HASH] %u looks, %u missed\n", looks.load(), missed.load());
#endif
	}
	else
	{
		hash = HashContent(bytes, length, seen.parts);
#ifdef HASH_CHECK
		if(same && seen.hash != hash) fprintf(stderr, "[HASH] changed: %08X, %u bytes, suspect %u\n", place, length, seen.suspect);
#endif
		if(!same)
			seen.suspect = 2, seen.next = 0;
		else if(seen.hash != hash)
			seen.suspect = 250;
		else if(seen.suspect != 0)
			seen.suspect--;
		seen.place = place, seen.length = length, seen.hash = hash;
	}
	seen.busy.store(false, std::memory_order_release);
	return hash;
}

bool CGSH_Gxm::IsImageKnown(uint64 hash) const
{
	return m_knownImages[hash % KNOWN_IMAGES].load(std::memory_order_relaxed) == static_cast<uint32>(hash >> 32);
}

// the oldest contents go first; those that GS memory still refers to stay
void CGSH_Gxm::DropContents()
{
	g_hostContentsDropped++;
	for(uint32 age : {300, 60, 0})
	{
		m_contents.RemoveIf([&](auto& content) {
			auto& c = *content;
			if(c.records || c.lastUse + age > m_frameNumber) return false;
			auto& known = m_knownImages[c.hash % KNOWN_IMAGES];
			if(known.load(std::memory_order_relaxed) == static_cast<uint32>(c.hash >> 32)) known.store(0, std::memory_order_relaxed);
			m_contentBytes -= c.bytes;
			return true;
		});
		if(m_contentBytes < CONTENT_BYTES * 3 / 4) break;
	}
}

// Each record in use has at least one block of its own, so there are never more than BLOCKS of them. More: some were
// lost (up to 0.41, about one a picture: after a quarter of an hour the numbers no longer fitted in m_owner).
#ifdef SM2_OLD_RECORDS // tests: the defect of 0.41
static constexpr bool OLD_RECORDS = true;
#else
static constexpr bool OLD_RECORDS = false;
#endif

uint32 CGSH_Gxm::CollectRecords()
{
	std::vector<uint32> owned(m_records.size());
	uint32 unstored = 0, wrong = 0;
	for(uint32 b = 0; b < BLOCKS; b++) owned[m_owner[b]]++, unstored += m_unstored[b];
	for(uint32 i = 1; i < m_records.size(); i++)
	{
		auto& r = m_records[i];
		if(r.owned == owned[i]) continue;
		wrong++;
		r.owned = owned[i];
		if(r.owned || !r.content) continue;
		r.content->records--;
		r = RECORD();
		m_freeRecords.push_back(i);
	}
	if(unstored != m_unstoredCount) wrong++;
	m_unstoredCount = unstored;
	return wrong;
}

uint32 CGSH_Gxm::NewRecord()
{
#ifdef SM2_FIRST_RECORD // tests: as if so many had been lost already
	if(m_records.size() < SM2_FIRST_RECORD) m_records.resize(SM2_FIRST_RECORD);
#endif
	if(!OLD_RECORDS && m_freeRecords.empty() && m_records.size() > BLOCKS + 1)
		HostLog("[GS] %u records of textures were lost", CollectRecords());
	if(m_freeRecords.empty())
	{
		m_records.emplace_back();
		return m_records.size() - 1;
	}
	uint32 record = m_freeRecords.back();
	m_freeRecords.pop_back();
	return record;
}

// One block of a conversion, from a quarter of a block of an upload. false: to be done now
bool CGSH_Gxm::ConvertLater(uint32 from, uint32 to, uint32 quarter)
{
	from /= 256, to /= 256;
	CONTENT* content;
	uint32 place;
	auto isUpload = [&](uint32 record) { return record && !m_records[record].colors && m_records[record].whole && m_records[record].content->psm != PSMCT24; };
	if(auto replaced = FindReplaced(from))
		content = replaced->content, place = replaced->place;
	else if(uint32 source = m_owner[from]; isUpload(source))
		content = m_records[source].content, place = m_place[from];
	else
		return false;
	if(!content || content->bytes > 1024 * 1024) return false;
	place = place * 4 + quarter;
	if(isUpload(m_owner[to]) && m_records[m_owner[to]].content == content && m_replacedCount < MOST_REPLACED && !FindReplaced(to))
	{
		auto& replaced = AddReplaced(to);
		replaced.content = content, replaced.place = m_place[to];
	}
	TouchBlock(to, REPLACE);
	if(m_records[m_convertRecord].colors != m_convertColors || m_records[m_convertRecord].content != content)
	{
		m_convertRecord = NewRecord();
		auto& r = m_records[m_convertRecord];
		r.content = content, r.colors = m_convertColors, r.whole = true;
		r.key = (content->hash ^ (static_cast<uint64>(content->psm) << 32 | content->w << 16 | content->h)) * 0x9E3779B97F4A7C15ull ^ m_convertColors->hash;
		content->records++;
		content->lastUse = m_frameNumber;
	}
	auto& r = m_records[m_convertRecord];
	r.blocks++, r.owned++;
	m_owner[to] = m_convertRecord;
	m_place[to] = place;
	m_unstored[to] = 1;
	m_unstoredCount++;
	return true;
}

// a texture made by conversions, or sent as an image of 32 bits: from now on as if the game had sent it as it uses it
void CGSH_Gxm::SetupConverted(const TEX0& tex0, uint32 width, uint32 height)
{
	typedef GsSwizzle::T8 T8;
	const uint32 ptr = tex0.GetBufPtr(), bw = tex0.nBufWidth;
	auto isSource = [](const RECORD& r) { return r.colors || (r.whole && r.content->psm == PSMCT32); };
	if(!isSource(m_records[m_owner[ptr / 256 % BLOCKS]])) return;
	if(tex0.nPsm != PSMT8 || (width % T8::BW) || (height % T8::BH) || width > bw * 64) return;
	uint32 a = 0x811C9DC5, b = 0x85EBCA77;
	bool all = true;
	EachBlock<T8>(ptr, bw, 0, 0, width, height, [&](uint32 block) {
		auto& r = m_records[m_owner[block]];
		all &= isSource(r);
		a = ((a << 13 | a >> 19) ^ (static_cast<uint32>(r.key) + m_place[block])) * 0x9E3779B1;
		b = ((b << 11 | b >> 21) ^ (static_cast<uint32>(r.key >> 32) + m_place[block] * 0xC2B2AE3D)) * 0x27D4EB2F;
	});
	if(!all) return;
	const uint64 hash = ((static_cast<uint64>(a) << 32 | b) ^ (static_cast<uint64>(width) << 32 | height)) * 0x9E3779B97F4A7C15ull;
	auto& slot = m_contents[hash];
	const bool known = slot != nullptr;
	if(!known)
	{
		EachBlock<T8>(ptr, bw, 0, 0, width, height, [&](uint32 block) { TouchBlock(block, READ); });
		slot = std::make_unique<CONTENT>();
		slot->psm = PSMT8, slot->w = width, slot->h = height, slot->bytes = width * height, slot->hash = hash;
		slot->data.reset(new uint8[slot->bytes]);
		DecodeTexture(tex0, slot->data.get(), width, 0, 0, width, height);
		m_contentBytes += slot->bytes;
	}
	else
		m_stats.texturesKept++;
	auto content = slot.get();
	content->lastUse = m_frameNumber;
	EachBlock<T8>(ptr, bw, 0, 0, width, height, [&](uint32 block) { if(m_owner[block]) Detach(block); });
	const uint32 record = NewRecord();
	auto& r = m_records[record];
	r.ptr = ptr, r.bw = bw, r.content = content, r.whole = true;
	content->records++;
	EachBlock<T8>(ptr, bw, 0, 0, width, height, [&](uint32 block) {
		if(m_owner[block] == record) return;
		m_owner[block] = record;
		m_place[block] = r.blocks++;
		m_unstored[block] = known;
	});
	r.owned = r.blocks;
	if(known) m_unstoredCount += r.blocks;
}

// a whole texture in one piece; false: to be done the plain way
// A picture of a film: a thousand squares of 16x16 in a row, all over one place, that never come back. To keep each one
// as a texture (its key, its copy, its record), then to store it a moment later, was half of the work of this thread.
// Straight to GS memory. Not those of which only the name came (m_imageShared): their data may have changed since.
bool CGSH_Gxm::IsFilmPiece(uint32 ptr, uint32 bw, uint32 x, uint32 y)
{
	constexpr uint32 ENOUGH = 32; // palettes do not move like this
	auto& f = m_film;
	const bool goesOn = f.ptr == ptr && f.bw == bw && (f.x != x || f.y != y);
	f.count = goesOn ? f.count + 1 : 0;
	f.nextX = 2 * x - f.x, f.nextY = 2 * y - f.y; // one step further, most of the time
	f.ptr = ptr, f.bw = bw, f.x = x, f.y = y;
	return f.now = f.count >= ENOUGH && !m_imageShared;
}

bool CGSH_Gxm::TransferContent(const BITBLTBUF& blt, uint32 x, uint32 y, uint32 w, uint32 h, const uint8* data, uint32 length)
{
	uint32 psm = blt.nDstPsm, ptr = blt.GetDstPtr(), bw = blt.nDstWidth, bits = psm == PSMT8 ? 8 : psm == PSMT4 ? 4 : psm == PSMCT24 ? 24 : 32;
	uint32 bytes = w * h * bits / 8;
	if(psm == PSMCT24 && (h != 16 || !IsPalette(psm, x, y, w, h) || !g_hostPalettes)) return false;
	if((psm != PSMT8 && psm != PSMT4 && psm != PSMCT32 && psm != PSMCT24) || !w || !h || !bw || (w & 7) || (bytes & 15) || length < bytes || x + w > 2048 || y + h > 2048) return false;
	if(psm == PSMCT32 && (bytes < 1024 || (bytes == 1024 && !g_hostPalettes))) return false; // small palettes: read back from GS memory at once
	m_stats.uploads++;
	if(psm == PSMCT32 && w == 16 && h == 16 && IsFilmPiece(ptr, bw, x, y))
	{
		m_stats.uploadsFilm++;
		return false;
	}
	const uint64 kind = (static_cast<uint64>(psm) << 48 | w << 16 | h) * 0x9E3779B97F4A7C15ull;
	uint64 hash = m_imageHash && bytes == length ? m_imageHash : HashContent(data, bytes);
	if(m_imageShared && !m_contents.Has(hash ^ kind))
	{
		m_stats.uploadsLate++;
		hash = HashContent(data, bytes); // what is there now
	}
	auto& slot = m_contents[hash ^ kind];
	if(slot) m_knownImages[hash % KNOWN_IMAGES].store(static_cast<uint32>(hash >> 32), std::memory_order_relaxed);
	if(!slot)
	{
		slot = std::make_unique<CONTENT>();
		slot->psm = psm, slot->w = w, slot->h = h, slot->bytes = bytes, slot->hash = hash;
		slot->data.reset(new uint8[bytes]);
		memcpy(slot->data.get(), data, bytes);
		m_contentBytes += bytes;
	}
	else
		m_stats.uploadsKnown++;
	auto content = slot.get();
	content->lastUse = m_frameNumber;

	// first the numbers of the blocks, then what is known about each one, in a loop that keeps its variables in registers
	if(const size_t most = static_cast<size_t>(w / 8 + 2) * (h / 8 + 2); m_blockList.size() < most) m_blockList.resize(most);
	uint16* const list = m_blockList.data();
	uint16* listEnd = list;
	EachBlock(psm, ptr, bw, x, y, w, h, [&](uint32 b) __attribute__((always_inline)) { *listEnd++ = static_cast<uint16>(b); });
	uint32 record = m_owner[list[0]];
	bool samePlace = false;
	if(record)
	{
		auto& r = m_records[record];
		samePlace = r.ptr == ptr && r.bw == bw && r.x == x && r.y == y && r.content->psm == psm && r.content->w == w && r.content->h == h;
		if(samePlace && r.content == content && r.owned == r.blocks)
		{
			m_stats.uploadsSame++;
			return true;
		}
	}
	// the batch being built may use what was there
	Flush();
	m_state.valid = false;
	const bool alone = samePlace && (OLD_RECORDS || m_records[record].owned == m_records[record].blocks);
	if(samePlace) Forget(record); // all of it is replaced
	if(!alone && x + y) TouchPixels(psm, ptr, bw, x, y, w, h, true); // what others have there
	record = NewRecord();
	const bool whole = WholeBlocks(psm == PSMCT24 ? PSMCT32 : psm, x, y, w, h);
	const bool all = whole || IsPalette(psm, x, y, w, h);
	uint32 count = 0, unstored = 0, loser = 0, lost = 0;
	uint16 *const owners = m_owner.data(), *const places = m_place.data();
	uint32* const versions = m_versions.data();
	uint8* const notStored = m_unstored.data();
	for(const uint16* at = list; at != listEnd;)
	{
		uint32 b = *at;
		const uint32 old = owners[b];
		if(old == record) { at++; continue; } // memory seen twice: the first place counts
		const uint32 start = count;
		if(old != 0 && old != loser)
		{
			if(lost) LoseBlocks(loser, lost);
			loser = lost = 0;
			const auto& o = m_records[old];
			// the start of a texture: one of another format is gone, also in the rest of these blocks (small levels of detail)
			const bool gone = all || o.content->psm != psm;
			if(gone && (o.whole || o.owned == 1)) loser = old;
			else
			{
				TouchBlock(b, gone ? REPLACE : WRITE);
				owners[b] = static_cast<uint16>(record), places[b] = static_cast<uint16>(count++), at++;
				continue;
			}
		}
		// nearly always, the next ones were part of the same texture: a loop that keeps its variables in registers
		uint32 sum = 0;
		do
		{
			sum += notStored[b];
			owners[b] = static_cast<uint16>(record);
			places[b] = static_cast<uint16>(count++);
			if(++at == listEnd) break;
			b = *at;
		} while(owners[b] == old);
		if(old) lost += count - start, unstored += sum;
	}
	if(lost) LoseBlocks(loser, lost);
	// apart: all of these pointers at once do not fit in the registers. A block seen twice changes twice, which is a change all the same
	for(const uint16* at = list; at != listEnd; at++)
	{
		const uint32 b = *at;
		notStored[b] = 1;
		versions[b]++;
	}
	auto& r = m_records[record];
	r.ptr = ptr, r.bw = bw, r.x = x, r.y = y, r.content = content;
	r.key = hash ^ kind;
	r.whole = whole;
	r.blocks = count;
	content->records++;
	m_unstoredCount -= unstored;
	r.owned = r.blocks;
	m_unstoredCount += r.blocks;
	m_trxCtx.nDirty = true;
	return true;
}

// a texture that is an upload, as it was sent
bool CGSH_Gxm::SetupContent(const TEX0& tex0, uint32 width, uint32 height, SceGxmTexture& texture)
{
	uint32 record = m_owner[tex0.GetBufPtr() / 256 % BLOCKS];
	if(!record) return false;
	auto& r = m_records[record];
	auto& c = *r.content;
	if(r.owned != r.blocks || r.ptr != tex0.GetBufPtr() || c.psm != tex0.nPsm || r.bw != tex0.nBufWidth || r.x || r.y || c.w != width || c.h < height || c.psm == PSMCT24) return false;
	bool indexed = c.psm != PSMCT32;
	if(!c.handle)
	{
		uint32 bytes = c.w * c.h * (indexed ? 1 : 4);
		auto mem = static_cast<uint8*>(AllocTexture(bytes));
		if(!mem) return false;
		if(c.psm == PSMT4)
		{
			const uint8x16_t low = vdupq_n_u8(15);
			for(uint32 i = 0; i < c.bytes; i += 16)
			{
				uint8x16_t v = vld1q_u8(c.data.get() + i);
				uint8x16x2_t pixels = {{vandq_u8(v, low), vshrq_n_u8(v, 4)}};
				vst2q_u8(mem + i * 2, pixels);
			}
		}
		else
			memcpy(mem, c.data.get(), bytes);
		auto storage = MakeLocal<STORAGE>();
		storage->owner = this;
		storage->data = mem;
		c.handle = storage;
		m_stats.texUploads++;
		m_stats.texBytes += bytes;
	}
	c.lastUse = c.handle->lastUse = m_frameNumber;
	return sceGxmTextureInitLinear(&texture, c.handle->data, indexed ? SCE_GXM_TEXTURE_FORMAT_P8_ABGR : SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, width, height, 0) >= 0;
}

//--------------------------------------------------------------- programs

void CGSH_Gxm::UNIFORM::Find(const SceGxmProgram* program, const char* name, uint32 floats)
{
	offset = -1;
	param = sceGxmProgramFindParameterByName(program, name);
	const uint32 size = 256; // floats: more than any of these programs has
	if(!param || sceGxmProgramGetDefaultUniformBufferSize(program) > size * 4 - 128) return;
	alignas(16) float values[96], place[2][size];
	for(uint32 i = 0; i < floats; i++) values[i] = 1000.5f + i;
	std::fill_n(place[0], size, -1.0f), std::fill_n(place[1], size, -2.0f);
	for(auto& p : place)
		if(sceGxmSetUniformDataF(p, param, 0, floats, values) < 0) return;
	uint32 at = 0;
	while(at + floats <= size && place[0][at] != values[0]) at++;
	if(at + floats > size) return;
	for(uint32 i = 0; i < size; i++)
	{
		const bool inside = i >= at && i < at + floats;
		if(place[0][i] != (inside ? values[i - at] : -1.0f) || place[1][i] != (inside ? values[i - at] : -2.0f)) return;
	}
	offset = at;
}

CGSH_Gxm::FRAGMENT* CGSH_Gxm::GetFragment(const GS_FS_KEY& key)
{
	auto& slot = m_fragments[key.Value()];
	if(!slot)
	{
		slot = std::make_unique<FRAGMENT>();
		char name[32];
		snprintf(name, sizeof(name), "gs_fs_%05x", key.Value());
		slot->shader = LoadShader(name, GsFragmentSource(key).c_str(), true);
		if(auto p = slot->shader.program)
		{
			static const char* names[FRAGMENT_UNIFORMS] = {"uTexSize", "uClamp", "uMisc", "uFog", "uBlendAB", "uBlendCD", "uScissor", "uMask"};
			for(int i = 0; i < FRAGMENT_UNIFORMS; i++) slot->uniforms[i].Find(p, names[i], 4);
			slot->uniformBytes = sceGxmProgramGetDefaultUniformBufferSize(p);
		}
	}
	return slot->shader.program ? slot.get() : nullptr;
}


#ifdef GPUBENCH
#include "gpu_bench.inl"
#endif
CGSH_Gxm::FIXED_BLEND CGSH_Gxm::GetFixedBlend(const ALPHA& alpha)
{
	// result = Cs * (cs * C + s1) + Cd * (cd * C + d1)
	int cs = (alpha.nA == ALPHABLEND_ABD_CS) - (alpha.nB == ALPHABLEND_ABD_CS), s1 = alpha.nD == ALPHABLEND_ABD_CS;
	int cd = (alpha.nA == ALPHABLEND_ABD_CD) - (alpha.nB == ALPHABLEND_ABD_CD), d1 = alpha.nD == ALPHABLEND_ABD_CD;
	FIXED_BLEND b = {SCE_GXM_BLEND_FUNC_ADD, SCE_GXM_BLEND_FACTOR_ONE, SCE_GXM_BLEND_FACTOR_ZERO, static_cast<float>(s1), static_cast<float>(cs), 0};
	if(cs < 0 && !s1) b.func = SCE_GXM_BLEND_FUNC_REVERSE_SUBTRACT, b.c = 1;
	if(alpha.nC == ALPHABLEND_C_AD)
	{
		// close to it: the target's alpha counts half as much for GXM
		b.one = 1, b.c = 0;
		if(cs) b.src = SCE_GXM_BLEND_FACTOR_DST_ALPHA;
		else if(!s1) b.src = SCE_GXM_BLEND_FACTOR_ZERO;
		b.dst = cd < 0 && d1 ? SCE_GXM_BLEND_FACTOR_ONE_MINUS_DST_ALPHA : cd > 0 && !d1 ? SCE_GXM_BLEND_FACTOR_DST_ALPHA : d1 ? SCE_GXM_BLEND_FACTOR_ONE : SCE_GXM_BLEND_FACTOR_ZERO;
		return b;
	}
	b.alphaIsC = cd != 0;
	b.dst = cd < 0 && d1 ? SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : cd > 0 && !d1 ? SCE_GXM_BLEND_FACTOR_SRC_ALPHA : d1 ? SCE_GXM_BLEND_FACTOR_ONE : SCE_GXM_BLEND_FACTOR_ZERO;
	return b;
}

SceGxmFragmentProgram* CGSH_Gxm::GetFragmentProgram(FRAGMENT* f, uint32 mask, const FIXED_BLEND* blend)
{
	const auto samples = Smooth(m_sceneTarget ? m_sceneTarget->width : 0); // of the scene that it is for
	const uint32 key = mask | (blend ? blend->func << 4 | blend->src << 8 | blend->dst << 12 | 1 << 16 : 0) | samples << 17;
	if(auto known = f->programs.Find(key)) return *known;
	auto& program = f->programs[key];
	{
		SceGxmBlendInfo info = {};
		info.colorMask = static_cast<uint8>(mask);
		info.colorFunc = info.alphaFunc = SCE_GXM_BLEND_FUNC_NONE;
		info.colorSrc = info.alphaSrc = SCE_GXM_BLEND_FACTOR_ONE;
		if(blend)
		{
			info.colorFunc = blend->func, info.colorSrc = blend->src, info.colorDst = blend->dst;
			info.alphaFunc = SCE_GXM_BLEND_FUNC_ADD, info.alphaDst = SCE_GXM_BLEND_FACTOR_ZERO;
		}
		int r = sceGxmShaderPatcherCreateFragmentProgram(patcher, f->shader.id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, samples,
		                                                 mask == 15 && !blend ? nullptr : &info, m_vsShader.program, &program);
		if(r < 0)
		{
			HostLog("[GS] fragment program: %08X", r);
			program = nullptr;
		}
	}
	return program;
}

//--------------------------------------------------------------- batches

void CGSH_Gxm::UpdateState()
{
	m_stateDirty = false;
	m_primMode = (m_nReg[GS_REG_PRMODECONT] & 1) ? m_nReg[GS_REG_PRIM] : m_nReg[GS_REG_PRMODE];
	auto prim = make_convertible<PRMODE>(m_primMode);
	unsigned c = prim.nContext;
	BATCH_STATE s;
	s.valid = true;
	s.prim = m_primMode & ~7ULL;
	s.test = m_nReg[GS_REG_TEST_1 + c];
	s.frame = m_nReg[GS_REG_FRAME_1 + c];
	s.zbuf = m_nReg[GS_REG_ZBUF_1 + c];
	s.scissor = m_nReg[GS_REG_SCISSOR_1 + c];
	// registers a draw does not use must not split batches
	s.alpha = prim.nAlpha ? m_nReg[GS_REG_ALPHA_1 + c] : 0;
	s.tex0 = prim.nTexture ? m_nReg[GS_REG_TEX0_1 + c] : 0;
	s.tex1 = prim.nTexture ? m_nReg[GS_REG_TEX1_1 + c] : 0;
	s.clamp = prim.nTexture ? m_nReg[GS_REG_CLAMP_1 + c] : 0;
	s.texa = prim.nTexture ? m_nReg[GS_REG_TEXA] : 0;
	s.fogcol = prim.nFog ? m_nReg[GS_REG_FOGCOL] : 0;
	if(m_state.valid && s.prim == m_state.prim && s.test == m_state.test && s.frame == m_state.frame && s.alpha == m_state.alpha &&
	   s.zbuf == m_state.zbuf && s.tex0 == m_state.tex0 && s.tex1 == m_state.tex1 && s.texa == m_state.texa && s.clamp == m_state.clamp &&
	   s.fogcol == m_state.fogcol && s.scissor == m_state.scissor)
	{
		auto offset = make_convertible<XYOFFSET>(m_nReg[GS_REG_XYOFFSET_1 + c]);
		float x = offset.GetX(), y = offset.GetY();
		if(x != m_offsetX || y != m_offsetY)
		{
			m_offsetX = x, m_offsetY = y;
			m_shareSerial++;
		}
		return;
	}
	Flush();
	m_state = s;
	auto offset = make_convertible<XYOFFSET>(m_nReg[GS_REG_XYOFFSET_1 + c]);
	m_offsetX = offset.GetX();
	m_offsetY = offset.GetY();
	auto zbuf = make_convertible<ZBUF>(s.zbuf);
	switch(zbuf.nPsm | 0x30)
	{
	case PSMZ32: m_depthScale = 1.0f / 4294967296.0f; break;
	case PSMZ24: m_depthScale = 1.0f / 16777216.0f; break;
	default: m_depthScale = 1.0f / 65536.0f; break;
	}
	m_converting = IsConversion();
	m_useUV = prim.nUseUV;
	auto tex0 = make_convertible<TEX0>(s.tex0);
	m_texelW = 1.0f / tex0.GetWidth(), m_texelH = 1.0f / tex0.GetHeight(); // powers of two: exact
}

// The batch is a clear: sprites side by side over the whole width, of one colour
// and one depth. One rectangle does it, up to the last column and row (the
// game's sprites end at 511.06, past the GS's last pixel but not past GXM's).
//
// The game also clears twice as fast: the depth buffer of a draw is the second
// half of the buffer to clear, its colour the first half. That is how it clears
// the depth before the HUD, and Spider-Man's shadow. The two halves are one
// buffer here: a depth buffer, or a target.
// true: nothing is left to draw.
bool CGSH_Gxm::ClearRectangle(uint32 firstVertex, uint32 width, uint32& rows, uint32& indices, bool& colorOnly)
{
	auto frame = make_convertible<FRAME>(m_state.frame);
	auto zbuf = make_convertible<ZBUF>(m_state.zbuf);
	auto test = make_convertible<TEST>(m_state.test);
	auto out = m_frames[m_frameNumber % FRAMES].vertices + firstVertex;
	uint32 base = frame.GetBasePtr();
	uint32 color = m_clear.color, z = m_clear.z;
	auto rectangle = [&](unsigned n, float y0, float y1, float depth, uint32 rgba) {
		const float w = static_cast<float>(width);
		const VTX v[4] = {{0, y0, depth, rgba, 0, 0, 1, 0xFF}, {w, y0, depth, rgba, 0, 0, 1, 0xFF}, {0, y1, depth, rgba, 0, 0, 1, 0xFF}, {w, y1, depth, rgba, 0, 0, 1, 0xFF}};
		memcpy(reinterpret_cast<uint8*>(out) + n * sizeof(v), v, sizeof(v));
	};
	bool split = frame.nPsm == PSMCT32 && (zbuf.nPsm | 0x30) == PSMZ32 && !frame.nMask && test.nDepthEnabled && !zbuf.nMask && !(rows & 31) && !(width & 63) &&
	             rows * 2 <= TARGET_HEIGHT && zbuf.GetBasePtr() == base + width * rows * 4 && (color == z || indices >= 12);
	if(!split)
	{
		rectangle(0, 0, static_cast<float>(rows), static_cast<float>(z), color);
		indices = 6;
		return false;
	}

	DepthPtr depth;
	TargetPtr same, other;
	for(auto& d : m_depths) if(d->basePtr == base && d->width == width && d->usedAt) depth = d;
	for(auto& t : m_targets)
	{
		if(t->width != width || !t->height) continue;
		LookAtNotes(t);
		if(t->basePtr == base) same = Is16(t->psm) ? same : t;
		else if(t->drawn && (!other || t->drawnAt > other->drawnAt)) other = t;
	}
	float h = static_cast<float>(rows);
	if(depth && (!same || depth->usedAt > same->usedAt))
	{
		// a depth buffer: through the current scene if it is there
		if(m_inScene && m_sceneDepth == depth) other = m_sceneTarget;
		if(other && BeginScene(other, depth, rows * 2))
		{
			uint32 first = color & depth->mask, second = z & depth->mask;
			rectangle(0, 0, first == second ? h * 2 : h, static_cast<float>(first), color);
			if(first != second) rectangle(1, h, h * 2, static_cast<float>(second), color);
			indices = first == second ? 6 : 12;
			if(same)
			{
				if(same->cleared && same->clearRows > rows) FillTarget(same);
				same->cleared = true, same->clearRows = rows, same->clearColor[0] = color, same->clearColor[1] = z;
			}
			GS_FS_KEY key = {};
			key.atst = ALPHA_TEST_ALWAYS;
			auto fragment = GetFragment(key);
			if(!fragment || !BeginScene(other, depth, rows * 2)) return true;
			depth->rows = std::max(depth->rows, rows * 2);
			m_told = {};
			sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_ALWAYS);
			sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_ENABLED);
			sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, 0, 0, width - 1, rows * 2 - 1);
			sceGxmSetVertexProgram(context, m_vertexProgram);
			sceGxmSetVertexStream(context, 0, out);
			// The colours stay: no colour program, or if GXM refuses that, one that writes no channel.
			// The uniforms are reserved after the programs are set, GXM forgets them otherwise.
			int r = -1;
			for(; m_clearMethod < 2; m_clearMethod++)
			{
				auto program = GetFragmentProgram(fragment, m_clearMethod ? 0 : 15, nullptr);
				void* fu = nullptr;
				if(!program) continue;
				sceGxmSetFragmentProgram(context, program);
				m_told = {};
				r = SetVertexUniforms(KIND_CPU, width, depth->scale) ? 0 : -1;
				if(r >= 0 && sceGxmProgramGetDefaultUniformBufferSize(fragment->shader.program)) r = sceGxmReserveFragmentDefaultUniformBuffer(context, &fu);
				if(r < 0) break;
				if(!m_clearMethod) sceGxmSetFrontFragmentProgramEnable(context, SCE_GXM_FRAGMENT_PROGRAM_DISABLED);
				r = sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, m_frames[m_frameNumber % FRAMES].indices + m_clear.firstIndex / 2, indices);
				if(!m_clearMethod) sceGxmSetFrontFragmentProgramEnable(context, SCE_GXM_FRAGMENT_PROGRAM_ENABLED);
				if(r >= 0) break;
				HostLog("[GS] clear of the depth, method %u: %08X", m_clearMethod, r);
			}
			if(r >= 0 && !m_clearSaid) HostLog("[GS] the depth is cleared (method %u)", m_clearMethod), m_clearSaid = true;
#ifdef DRAWLOG
			extern int g_drawLog;
			if(g_drawLog) HostLog("[DRAW] CLEAR of the depth %06X, %u rows, by the scene of %06X", base, rows * 2, other->basePtr);
#endif
			m_stats.draws++;
			m_drawCallCount++;
			m_drawnSincePresent = true;
			return true;
		}
	}
	// a target: the second half's depths are colours
	rectangle(0, 0, color == z ? h * 2 : h, 0, color);
	if(color != z) rectangle(1, h, h * 2, 0, z);
	indices = color == z ? 6 : 12;
	rows *= 2;
	colorOnly = true;
	return false;
}

// for the program that was set last
static inline bool IsSame(const void* a, const void* b, uint32 quads)
{
	auto x = static_cast<const uint8*>(a), y = static_cast<const uint8*>(b);
	uint8x16_t differs = veorq_u8(vld1q_u8(x), vld1q_u8(y));
	for(uint32 i = 1; i < quads; i++) differs = vorrq_u8(differs, veorq_u8(vld1q_u8(x + i * 16), vld1q_u8(y + i * 16)));
	return !vget_lane_u64(vreinterpret_u64_u8(vorr_u8(vget_low_u8(differs), vget_high_u8(differs))), 0);
}

bool CGSH_Gxm::SetVertexUniforms(uint32 kind, float width, float depthScale)
{
	const float fog = (0xFF - m_batchFog) / 255.0f;
	const bool mesh = kind >= KIND_MESH, gpuVertices = kind != KIND_CPU;
	alignas(16) const float values[4][4] = {
	    {2.0f / width, -1.0f, -2.0f / TARGET_HEIGHT, 1.0f},
	    {depthScale, 0, 0, 0},
	    {gpuVertices ? 1 / 16.0f : 1, gpuVertices ? m_batchOffsetX : 0, gpuVertices ? m_batchOffsetY : 0, gpuVertices ? 65536.0f : 0},
	    {gpuVertices ? 0.0f : 1.0f, gpuVertices ? fog : 0, gpuVertices ? 0.0f : 1.0f, gpuVertices ? 1.0f : 0.0f},
	};
	const uint32 serial = mesh ? m_meshSerials[m_batchSlot] : 0;
	auto& told = m_told;
	if(told.vertexUniforms && told.meshSerial == serial && IsSame(told.vertex, values, 4)) return true;
	void* buffer = nullptr;
	told.vertexUniforms = false;
	if(sceGxmReserveVertexDefaultUniformBuffer(context, &buffer) < 0) return false;
	const auto& params = GetParams(kind);
	auto to = static_cast<float*>(buffer);
	params.scale.Set(to, values[0], 4), params.depth.Set(to, values[1], 4), params.place.Set(to, values[2], 4), params.fogs.Set(to, values[3], 4);
	if(mesh) params.mesh.Set(to, m_meshConstants[m_batchSlot].values[0], (kind == KIND_BOXES ? BOX_USED : kind == KIND_SCENE ? SCENE_USED : kind == KIND_PEOPLE ? PEOPLE_USED : kind == KIND_BUILDING ? BUILDING_USED : kind == KIND_MIRROR ? MIRROR_USED : MESH_CONSTANTS::COUNT) * 4);
	memcpy(told.vertex, values, sizeof(values));
	told.meshSerial = serial;
	told.vertexUniforms = true;
	return true;
}

void CGSH_Gxm::Flush()
{
	const uint32 kind = m_batchKind;
	const uint16* const list = m_batchList;
	m_batchKind = KIND_CPU;
	m_batchList = nullptr;
	if(!m_batchIndices) // nearly half of the times
	{
		m_box = {};
		m_batchVertices = 0;
		m_shareSerial++;
		m_batchVertex = m_vertexPos, m_batchIndex = m_indexPos;
		return;
	}
	uint32 vertices = m_batchVertices, indices = m_batchIndices;
	uint32 firstVertex = m_batchVertex, firstIndex = m_batchIndex;
	auto box = m_box;
	m_box = {};
	m_batchVertices = m_batchIndices = 0;
	m_shareSerial++; // vertices pushed so far belong to the batch that ends here
	m_batchVertex = m_vertexPos;
	m_batchIndex = m_indexPos;
	if(!indices || !m_ready) return;
	ApplyConversions();

	auto prim = make_convertible<PRMODE>(m_state.prim);
	auto test = make_convertible<TEST>(m_state.test);
	auto frame = make_convertible<FRAME>(m_state.frame);
	auto zbuf = make_convertible<ZBUF>(m_state.zbuf);
	auto alpha = make_convertible<ALPHA>(m_state.alpha);
	auto tex0 = make_convertible<TEX0>(m_state.tex0);
	auto tex1 = make_convertible<TEX1>(m_state.tex1);
	auto texa = make_convertible<TEXA>(m_state.texa);
	auto clamp = make_convertible<CLAMP>(m_state.clamp);
	auto fogcol = make_convertible<FOGCOL>(m_state.fogcol);
	auto scissor = make_convertible<SCISSOR>(m_state.scissor);

	if(kind == KIND_VOLUMES) return ShadowVolumes(indices); // DrawVolumes has looked at the rest
	if(kind == KIND_CPU)
	{
		if((m_shadows.stage || frame.nPsm == PSMZ24) && ShadowPass(firstVertex, firstIndex, indices)) return;
	}
	else if(m_shadows.stage) // the game's passes all come one vertex at a time: this is something else
	{
		CloseShadows();
		m_shadows.stage = SHADOWS::NONE;
	}

	// The game copies the green of a target to its alpha by looking at it as one of 16 bits, twice as high (its
	// own texture, a mask in the middle of the colours). Not done: here that would be another target, filled from GS
	// memory and that nothing reads.
	if(g_hostShuffle && prim.nTexture && Is16(frame.nPsm) && Is16(tex0.nPsm) && tex0.GetBufPtr() == frame.GetBasePtr() && frame.nMask)
	{
		auto real = FindTarget(frame.GetBasePtr(), frame.GetWidth(), PSMCT32, false);
		auto view = FindTarget(frame.GetBasePtr(), frame.GetWidth(), frame.nPsm, false);
		if(real && real->drawn && (!view || view->drawnAt < real->drawnAt)) return;
	}

	// texture first: decoding or reading a target back may end the scene
	SceGxmTexture texture;
	float scale[2] = {1, 1};
	bool partS = false, partT = false, nativeS = false, nativeT = false;
	GS_FS_KEY key = {};
	key.atst = ALPHA_TEST_ALWAYS;
	if(prim.nTexture)
	{
		if(m_shadows.stage == SHADOWS::APPLY) texture = m_shadows.softTexture;
		else if(!SetupTexture(tex0, texture, scale)) return;
		key.tex = 1;
		key.function = tex0.nFunction;
		key.texAlpha = tex0.nColorComp;
		key.rgb24 = CGsPixelFormats::IsPsm24Bits(tex0.nPsm) ? 1 : 0;
		key.clampS = clamp.nWMS == CLAMP_MODE_REGION_CLAMP ? 1 : clamp.nWMS == CLAMP_MODE_REGION_REPEAT ? 2 : 0;
		key.clampT = clamp.nWMT == CLAMP_MODE_REGION_CLAMP ? 1 : clamp.nWMT == CLAMP_MODE_REGION_REPEAT ? 2 : 0;
		// corner of a target: the texture's edges are not the target's, the
		// program clamps or repeats
		partS = scale[0] != 1, partT = scale[1] != 1;
		if(partS && !key.clampS) key.clampS = clamp.nWMS == CLAMP_MODE_REPEAT ? 2 : 1;
		else partS = false;
		if(partT && !key.clampT) key.clampT = clamp.nWMT == CLAMP_MODE_REPEAT ? 2 : 1;
		else partT = false;
		// Bounds that are the texture's own edges: the texture unit does it, and the program has nothing to compute (a target
		// is seen as high as the texture is). The game's blur, seen from the roofs, is made of such reads.
		if(key.clampS == 1 && scale[0] == 1 && clamp.GetMinU() == 0 && clamp.GetMaxU() + 1 == tex0.GetWidth()) key.clampS = 0, nativeS = true;
		if(key.clampT == 1 && (partT || (clamp.GetMinV() == 0 && clamp.GetMaxV() + 1 == tex0.GetHeight())) && scale[1] <= 1 && (scale[1] == 1 || sceGxmTextureSetHeight(&texture, tex0.GetHeight()) >= 0)) key.clampT = 0, scale[1] = 1, nativeT = true;
		sceGxmTextureSetUAddrMode(&texture, key.clampS || nativeS ? SCE_GXM_TEXTURE_ADDR_CLAMP : clamp.nWMS == CLAMP_MODE_REPEAT ? SCE_GXM_TEXTURE_ADDR_REPEAT : SCE_GXM_TEXTURE_ADDR_CLAMP);
		sceGxmTextureSetVAddrMode(&texture, key.clampT || nativeT ? SCE_GXM_TEXTURE_ADDR_CLAMP : clamp.nWMT == CLAMP_MODE_REPEAT ? SCE_GXM_TEXTURE_ADDR_REPEAT : SCE_GXM_TEXTURE_ADDR_CLAMP);
		sceGxmTextureSetMagFilter(&texture, tex1.nMagFilter ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
		bool minLinear = tex1.nMinFilter == MIN_FILTER_LINEAR || tex1.nMinFilter >= MIN_FILTER_LINEAR_MIP_NEAREST;
		sceGxmTextureSetMinFilter(&texture, minLinear ? SCE_GXM_TEXTURE_FILTER_LINEAR : SCE_GXM_TEXTURE_FILTER_POINT);
	}

	bool colorOnly = false;
	uint32 clearRows = 0;
	if(box.uniform && box.sprites && !prim.nTexture && !prim.nAlpha && !prim.nFog && (!test.nAlphaEnabled || test.nAlphaMethod == ALPHA_TEST_ALWAYS) &&
	   (!test.nDepthEnabled || test.nDepthMethod == DEPTH_TEST_ALWAYS) && box.x0 <= 0 && box.y0 <= 0 && box.x1 > frame.GetWidth() - 1.0f && box.y1 <= TARGET_HEIGHT &&
	   box.area >= (box.x1 - box.x0) * (box.y1 - box.y0) * 0.999f && !scissor.scax0 && !scissor.scay0 && scissor.scax1 + 1 >= frame.GetWidth() && scissor.scay1 + 1 >= box.y1)
	{
		clearRows = static_cast<uint32>(std::ceil(box.y1));
		m_clear = {box.color, box.z, firstIndex};
		if(ClearRectangle(firstVertex, frame.GetWidth(), clearRows, indices, colorOnly)) return;
		box.x1 = static_cast<float>(frame.GetWidth());
		box.y1 = static_cast<float>(clearRows);
		box.area = (box.x1 - box.x0) * (box.y1 - box.y0);
	}

	auto target = FindTarget(frame.GetBasePtr(), frame.GetWidth(), frame.nPsm, true);
	if(!target) return;
	uint32 x0 = scissor.scax0, y0 = scissor.scay0;
	uint32 x1 = std::min<uint32>(scissor.scax1 + 1, target->width), y1 = std::min<uint32>(scissor.scay1 + 1, TARGET_HEIGHT);
	if(colorOnly) y1 = clearRows; // the scissor is about its first half
	if(x0 >= x1 || y0 >= y1) return;
	uint32 rows = std::min<uint32>(y1, static_cast<uint32>(std::ceil(std::max(box.y1, 0.0f))));
	if(rows <= y0) return; // nothing inside the scissor
	// opaque sprites side by side over all the rows (a clear, a copy): what
	// was there before does not matter
	bool readsTarget = prim.nAlpha && (alpha.nA == ALPHABLEND_ABD_CD || alpha.nB == ALPHABLEND_ABD_CD || alpha.nD == ALPHABLEND_ABD_CD || alpha.nC == ALPHABLEND_C_AD);
	bool plain = !readsTarget && (!test.nAlphaEnabled || test.nAlphaMethod == ALPHA_TEST_ALWAYS) &&
	             (!test.nDepthEnabled || test.nDepthMethod == DEPTH_TEST_ALWAYS) && (frame.nMask == 0 || (frame.nPsm == PSMCT24 && !(frame.nMask & 0xFFFFFF)));
	bool covers = box.sprites && box.x0 <= 0 && box.y0 <= 0 && box.x1 >= target->width && x0 == 0 && y0 == 0 && x1 == target->width &&
	              box.area >= (box.x1 - box.x0) * (box.y1 - box.y0) * 0.999f;
	if(plain && covers && y1 >= box.y1) DiscardTarget(target, static_cast<uint32>(box.y1));
	RefreshTarget(target, rows);

	bool depthTest = test.nDepthEnabled && test.nDepthMethod != DEPTH_TEST_ALWAYS;
	bool depthWrite = test.nDepthEnabled && !zbuf.nMask && !colorOnly;
	DepthPtr depth;
	if(depthTest || depthWrite)
	{
		depth = FindDepth(zbuf.GetBasePtr(), target->width);
		if(!depth) return;
		depth->scale = m_depthScale;
		depth->mask = (zbuf.nPsm | 0x30) == PSMZ32 ? 0xFFFFFFFF : (zbuf.nPsm | 0x30) == PSMZ24 ? 0xFFFFFF : 0xFFFF;
	}
	else if(m_inScene && m_sceneTarget == target)
		depth = m_sceneDepth; // not used: no other scene for it
	else if(!colorOnly)
		depth = FindDepth(zbuf.GetBasePtr(), target->width);
	// (after the shadows, the game's depth buffer has the small copy in it: nothing reads it before it is cleared)
	if(!BeginScene(target, depth, m_shadows.stage == SHADOWS::APPLY ? TARGET_HEIGHT : depthWrite ? clearRows : 0)) return;
	if(depth && (depthTest || depthWrite)) depth->rows = std::max(depth->rows, rows);

	const uint32 texKey = key.Value();
	uint64 mix = m_state.prim ^ m_state.test * 0x9E3779B1 ^ (m_state.alpha + (m_state.zbuf << 40)) ^ m_state.frame * 0x85EBCA77 ^ m_state.clamp ^ (m_state.fogcol << 7) ^ (m_state.texa << 13) ^ m_state.scissor * 0xC2B2AE3D ^ (static_cast<uint64>(texKey) << 50);
	mix ^= mix >> 32;
	auto& last = m_lastDraws[(static_cast<uint32>(mix) * 0x9E3779B1u) >> 26];
	const bool same = last.valid && g_hostSameDraw && !colorOnly && last.texKey == texKey && last.width == target->width && last.bottom == y1 && last.state.prim == m_state.prim &&
	                  last.state.test == m_state.test && last.state.frame == m_state.frame && last.state.zbuf == m_state.zbuf && last.state.scissor == m_state.scissor &&
	                  last.state.alpha == m_state.alpha && last.state.texa == m_state.texa && last.state.clamp == m_state.clamp && last.state.fogcol == m_state.fogcol;
	uint32 mask = 0;
	struct PASS
	{
		unsigned inverse;
		uint32 mask;
		bool depth;
	} passes[2];
	int passCount = 1;
	int smoke = 0; // 1, 2: its programs
	FIXED_BLEND fixedBlend = {};
	if(same)
	{
		m_stats.drawsSame++;
		key = last.key, fixedBlend = last.fixedBlend;
		passes[0] = {last.key.atstInverse, last.mask, last.depthWrite};
	}
	else
	{
		if(!(frame.nMask & 0x000000FF)) mask |= SCE_GXM_COLOR_MASK_R;
		if(!(frame.nMask & 0x0000FF00)) mask |= SCE_GXM_COLOR_MASK_G;
		if(!(frame.nMask & 0x00FF0000)) mask |= SCE_GXM_COLOR_MASK_B;
		if(!(frame.nMask & 0xFF000000) && frame.nPsm != PSMCT24) mask |= SCE_GXM_COLOR_MASK_A;

		// (A - B) * C + D; the usual "Cs, FIX = 1.0" needs no read of the target
		bool opaque = !prim.nAlpha || (alpha.nA == alpha.nB && alpha.nD == ALPHABLEND_ABD_CS) ||
		              (alpha.nA == ALPHABLEND_ABD_CS && alpha.nB != ALPHABLEND_ABD_CS && alpha.nD == alpha.nB && alpha.nC == ALPHABLEND_C_FIX && alpha.nFix == 0x80);
		key.blend = opaque ? 0 : 1;
#ifdef BLENDSTAT
		if(prim.nAlpha && !opaque)
		{
			static std::map<std::string, std::pair<int, int>> stat;
			static int n = 0;
			char k[120];
			snprintf(k, sizeof(k), "(%d-%d)*%d+%d fix %02X psm %02X alphaWritten %d atst %d ref %02X fail %d z %d", (int)alpha.nA, (int)alpha.nB, (int)alpha.nC, (int)alpha.nD, alpha.nC == 2 ? (int)alpha.nFix : 0, (int)frame.nPsm, !!(mask & SCE_GXM_COLOR_MASK_A),
			         test.nAlphaEnabled ? (int)test.nAlphaMethod : 1, (int)test.nAlphaRef, (int)test.nAlphaFail, depthWrite);
			auto& s = stat[k]; s.first++, s.second += indices / 3;
			if(++n % 200 == 0) for(auto& e : stat) HostLog("[BLEND] %7d draws %8d triangles %s", e.second.first, e.second.second, e.first.c_str());
		}
#endif
		key.fog = prim.nFog;
		key.scissor = (x0 & 31) || (y0 & 31) || ((x1 & 31) && x1 != target->width) || (y1 & 31);

		// A failed alpha test can still write the colour or the depth alone:
		// that takes a second pass with the opposite test
		passes[0] = {0, mask, depthWrite}, passes[1] = {1, 0, false};
		if(test.nAlphaEnabled)
		{
			key.atst = test.nAlphaMethod;
			if(test.nAlphaFail == ALPHA_TEST_FAIL_FBONLY) passes[1] = {1, mask, false};
			else if(test.nAlphaFail == ALPHA_TEST_FAIL_ZBONLY) passes[1] = {1, 0, depthWrite};
			else if(test.nAlphaFail == ALPHA_TEST_FAIL_RGBONLY) passes[1] = {1, mask & ~static_cast<uint32>(SCE_GXM_COLOR_MASK_A), false};
			bool failWrites = passes[1].mask || passes[1].depth;
			if(key.atst == ALPHA_TEST_NEVER) // everything fails: only the second pass
			{
				key.atst = ALPHA_TEST_ALWAYS;
				passes[0] = {0, passes[1].mask, passes[1].depth};
			}
			else if(key.atst != ALPHA_TEST_ALWAYS && failWrites)
				passCount = 2;
		}
		// Smoke, fire, halos have their own programs. The first has no alpha test: what it would throw away (alpha 0) leaves the picture as it
		// was once blended, as long as neither the depth nor the alpha is written. The alpha that they write is the one of (Cs - Cd) * As + Cd.
		const bool writesAlpha = passes[0].mask & SCE_GXM_COLOR_MASK_A, test0 = key.atst == ALPHA_TEST_GREATER && !test.nAlphaRef;
		if(g_hostSmoke && m_smoke[0].shader.program && m_smoke[1].shader.program && m_fixedBlend && key.blend && key.tex && !key.function && key.texAlpha && !key.rgb24 && !key.clampS && !key.clampT && !key.fog && !key.scissor &&
		   (key.atst == ALPHA_TEST_ALWAYS || test0) && passCount == 1 && alpha.nC == ALPHABLEND_C_AS && alpha.nD == ALPHABLEND_ABD_CD && alpha.nA == ALPHABLEND_ABD_CS &&
		   (alpha.nB == ALPHABLEND_ABD_CD || (alpha.nB == ALPHABLEND_ABD_ZERO && !writesAlpha)))
			smoke = test0 && (passes[0].depth || writesAlpha) ? 2 : 1;
	}
	static const SceGxmDepthFunc depthFuncs[4] = {SCE_GXM_DEPTH_FUNC_NEVER, SCE_GXM_DEPTH_FUNC_ALWAYS, SCE_GXM_DEPTH_FUNC_GREATER_EQUAL, SCE_GXM_DEPTH_FUNC_GREATER};
	auto& told = m_told;
	if(const int func = depthTest ? depthFuncs[test.nDepthMethod] : SCE_GXM_DEPTH_FUNC_ALWAYS; func != told.depthFunc)
	{
		sceGxmSetFrontDepthFunc(context, static_cast<SceGxmDepthFunc>(func));
		told.depthFunc = func;
	}
	if(told.clip[0] != x0 || told.clip[1] != y0 || told.clip[2] != x1 || told.clip[3] != y1)
	{
		sceGxmSetRegionClip(context, SCE_GXM_REGION_CLIP_OUTSIDE, x0, y0, x1 - 1, y1 - 1);
		told.clip[0] = x0, told.clip[1] = y0, told.clip[2] = x1, told.clip[3] = y1;
	}
	auto vertexProgram = kind == KIND_CPU ? m_vertexProgram : kind == KIND_STRIPS ? m_stripProgram : kind == KIND_BOXES ? m_boxProgram : kind == KIND_PEOPLE ? m_peopleProgram : kind == KIND_BUILDING ? m_buildingProgram : kind == KIND_MIRROR ? m_mirrorProgram : kind == KIND_SCENE ? m_sceneProgram : m_meshPrograms[kind == KIND_MESH_UNSIGNED];
	if(vertexProgram != told.vertexProgram)
	{
		sceGxmSetVertexProgram(context, vertexProgram);
		told.vertexProgram = vertexProgram;
		told.vertexUniforms = false; // GXM forgets them
	}
	if(kind >= KIND_MESH) m_stats.meshDraws++;
	auto& data = m_frames[m_frameNumber % FRAMES];
	sceGxmSetVertexStream(context, 0, kind == KIND_BOXES ? m_boxTables->corners : kind != KIND_CPU ? m_batchFrom : data.vertices + firstVertex);
	if(kind == KIND_PEOPLE) sceGxmSetVertexUniformBuffer(context, 0, m_batchBones);
	if(kind == KIND_BOXES) sceGxmSetVertexStream(context, 1, m_batchFrom), sceGxmSetVertexStream(context, 2, reinterpret_cast<const uint8*>(data.indices) + firstIndex);
	if(prim.nTexture && !(told.textureKnown && IsSame(&told.texture, &texture, 1)))
	{
		sceGxmSetFragmentTexture(context, 0, &texture);
		told.texture = texture, told.textureKnown = true;
	}

#ifdef DRAWLOG
	{
		extern int g_drawLog;
		if(g_drawLog && kind != KIND_CPU) HostLog("[DRAW] %u triangles by the geometry's threads, frame %06X tex %06X", indices / 3, (int)frame.GetBasePtr(), (int)tex0.GetBufPtr());
		else if(g_drawLog)
		{
			float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
			auto v = reinterpret_cast<const float*>(data.vertices + firstVertex);
			auto idx = data.indices + firstIndex / 2;
			for(uint32 i = 0; i < indices; i++) for(int k = 0; k < 3; k++) { float f = v[idx[i] * 8 + k]; lo[k] = std::min(lo[k], f), hi[k] = std::max(hi[k], f); }
			HostLog("[DRAW] frame %06X psm %02X fbmsk %08X | z %06X psm %02X zmsk %d test %d/%d | atst %d m%d ref %02X fail %d | tex %d %06X psm %02X %dx%d | abe %d %d%d%d%d fix %02X | tri %u x %.4g..%.4g y %.4g..%.4g z %.9g..%.9g col %08X box %d area %.0f", (int)frame.GetBasePtr(), (int)frame.nPsm, (unsigned)frame.nMask,
			    (int)zbuf.GetBasePtr(), (int)(zbuf.nPsm | 0x30), (int)zbuf.nMask, (int)test.nDepthEnabled, (int)test.nDepthMethod, (int)test.nAlphaEnabled, (int)test.nAlphaMethod, (int)test.nAlphaRef, (int)test.nAlphaFail,
			    (int)prim.nTexture, (int)tex0.GetBufPtr(), (int)tex0.nPsm, (int)tex0.GetWidth(), (int)tex0.GetHeight(), (int)prim.nAlpha, (int)alpha.nA, (int)alpha.nB, (int)alpha.nC, (int)alpha.nD, (int)alpha.nFix,
			    indices / 3, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], ((const uint32*)v)[idx[0] * 8 + 3], box.sprites, box.area);
			if(g_drawLog > 1 && frame.nPsm != PSMCT32 + 64 && target->width == 256 || g_drawLog > 1 && prim.nTexture && tex0.nBufWidth == 4 && tex0.nPsm == PSMCT32 && tex0.GetWidth() == 256)
			{
				HostLog("[REGS] prim %llX test %llX frame %llX zbuf %llX alpha %llX tex0 %llX tex1 %llX clamp %llX texa %llX scissor %llX colclamp %d dthe %d pabe %d fba %d offset %g %g", (long long)m_state.prim, (long long)m_state.test, (long long)m_state.frame, (long long)m_state.zbuf, (long long)m_state.alpha, (long long)m_state.tex0, (long long)m_state.tex1, (long long)m_state.clamp, (long long)m_state.texa, (long long)m_state.scissor, (int)m_nReg[0x46], (int)m_nReg[0x45], (int)m_nReg[0x49], (int)m_nReg[0x4A], m_offsetX, m_offsetY);
				if(box.sprites) for(uint32 i = 0; i < indices; i += 3) { auto p = [&](int k) { return v + idx[i + k] * 8; }; HostLog("[TRI] %g %g st %g %g q %g | %g %g st %g %g | %g %g st %g %g", p(0)[0], p(0)[1], p(0)[4], p(0)[5], p(0)[6], p(1)[0], p(1)[1], p(1)[4], p(1)[5], p(2)[0], p(2)[1], p(2)[4], p(2)[5]); }
				if(prim.nTexture && tex0.nPsm == PSMT8H) { auto c = GetColors(tex0); for(uint32 i = 0; i < c->count; i += 8) HostLog("[PAL] %3u: %08X %08X %08X %08X %08X %08X %08X %08X", i, c->entries[i], c->entries[i + 1], c->entries[i + 2], c->entries[i + 3], c->entries[i + 4], c->entries[i + 5], c->entries[i + 6], c->entries[i + 7]); }
				if(!prim.nTexture && indices > 1000) for(uint32 i = 0; i < indices; i += 3) { auto p = [&](int k) { return v + idx[i + k] * 8; }; HostLog("[VOL] %08X %08X %08X | %g %g %.10g | %g %g %.10g | %g %g %.10g", ((const uint32*)p(0))[3], ((const uint32*)p(1))[3], ((const uint32*)p(2))[3], p(0)[0], p(0)[1], p(0)[2], p(1)[0], p(1)[1], p(1)[2], p(2)[0], p(2)[1], p(2)[2]); }
			}
		}
	}
#endif
	for(int p = 0; p < passCount; p++)
	{
		auto& pass = passes[p];
		if(!pass.mask && !pass.depth) continue;
		key.atstInverse = pass.inverse;
		FRAGMENT* fragment = same ? last.fragment : nullptr;
		SceGxmFragmentProgram* program = same ? last.program : nullptr;
		for(int attempt = 0; attempt < 3 && !program; attempt++)
		{
			key.fixed = key.blend && m_fixedBlend;
			if(key.fixed) fixedBlend = GetFixedBlend(alpha);
			if(smoke) fixedBlend.src = SCE_GXM_BLEND_FACTOR_SRC_ALPHA; // its program leaves that to GXM too
			fragment = smoke ? &m_smoke[smoke - 1] : GetFragment(key);
			// programs that read the target mask their channels themselves
			if(fragment) program = GetFragmentProgram(fragment, key.blend && !key.fixed ? 15 : pass.mask, key.fixed ? &fixedBlend : nullptr);
			if(program || g_hostBlend == 1) break;
			if(key.blend && !key.fixed) m_fixedBlend = true, HostLog("[GS] no program reads the target's colour: GXM's blending from now on");
			else if(key.scissor) key.scissor = 0; // by tiles of 32x32
			else break;
		}
		if(!program) continue;
		if(program != told.fragmentProgram)
		{
			sceGxmSetFragmentProgram(context, program);
			told.fragmentProgram = program;
			told.fragmentUniforms = false;
		}
		if(told.depthWrite != static_cast<int>(pass.depth))
		{
			sceGxmSetFrontDepthWriteEnable(context, pass.depth ? SCE_GXM_DEPTH_WRITE_ENABLED : SCE_GXM_DEPTH_WRITE_DISABLED);
			told.depthWrite = pass.depth;
		}
		if(!SetVertexUniforms(kind, target->width, m_depthScale)) continue;

		const uint32 texWidth = prim.nTexture ? tex0.GetWidth() : 0, texHeight = prim.nTexture ? tex0.GetHeight() : 0;
		if(!same || m_last != &last || !told.fragmentUniforms || m_lastTexWidth != texWidth || m_lastTexHeight != texHeight || m_lastScale[0] != scale[0] || m_lastScale[1] != scale[1] || m_lastPartS != partS || m_lastPartT != partT)
		{
			alignas(16) float values[FRAGMENT_UNIFORMS][4];
			auto set = [&values](FRAGMENT_UNIFORM which, float x, float y, float z, float w) {
				auto& v = values[which];
				v[0] = x, v[1] = y, v[2] = z, v[3] = w;
			};
			if(prim.nTexture)
			{
				float w = tex0.GetWidth(), h = tex0.GetHeight();
				float lo[2] = {static_cast<float>(clamp.GetMinU()), static_cast<float>(clamp.GetMinV())};
				float hi[2] = {static_cast<float>(clamp.GetMaxU()), static_cast<float>(clamp.GetMaxV())};
				if(partS) lo[0] = clamp.nWMS == CLAMP_MODE_REPEAT ? w - 1 : 0, hi[0] = clamp.nWMS == CLAMP_MODE_REPEAT ? 0 : w - 1;
				if(partT) lo[1] = clamp.nWMT == CLAMP_MODE_REPEAT ? h - 1 : 0, hi[1] = clamp.nWMT == CLAMP_MODE_REPEAT ? 0 : h - 1;
				if(key.clampS == 2) lo[0] += 1; // region repeat: MINU = mask, MAXU = fixed bits
				if(key.clampT == 2) lo[1] += 1;
				set(TEX_SIZE, w, h, 1 / w, 1 / h);
				set(CLAMP_AT, lo[0], lo[1], hi[0], hi[1]);
			}
			else
				set(TEX_SIZE, 0, 0, 0, 0), set(CLAMP_AT, 0, 0, 0, 0);
			set(MISC, texa.nTA0 / 255.0f, GsAlphaLimit(key.atst, test.nAlphaRef), scale[0], scale[1]);
			set(FOG, fogcol.nFCR / 255.0f, fogcol.nFCG / 255.0f, fogcol.nFCB / 255.0f, alpha.nD == ALPHABLEND_ABD_CD);
			if(key.fixed) set(BLEND_AB, fixedBlend.one, fixedBlend.c, fixedBlend.alphaIsC, 0);
			else set(BLEND_AB, alpha.nA == ALPHABLEND_ABD_CS, alpha.nA == ALPHABLEND_ABD_CD, alpha.nB == ALPHABLEND_ABD_CS, alpha.nB == ALPHABLEND_ABD_CD);
			set(BLEND_CD, alpha.nC == ALPHABLEND_C_AS, alpha.nC == ALPHABLEND_C_AD, alpha.nC == ALPHABLEND_C_FIX ? alpha.nFix / 128.0f : 0,
			    alpha.nD == ALPHABLEND_ABD_CS);
			set(SCISSOR_AT, x0, y0, x1, y1);
			set(MASK, !!(pass.mask & SCE_GXM_COLOR_MASK_R), !!(pass.mask & SCE_GXM_COLOR_MASK_G), !!(pass.mask & SCE_GXM_COLOR_MASK_B),
			    !!(pass.mask & SCE_GXM_COLOR_MASK_A));
			if(!told.fragmentUniforms || !IsSame(told.fragment, values, FRAGMENT_UNIFORMS))
			{
				void* buffer = nullptr;
				told.fragmentUniforms = false;
				if(fragment->uniformBytes)
				{
					if(sceGxmReserveFragmentDefaultUniformBuffer(context, &buffer) < 0) continue;
					for(int i = 0; i < FRAGMENT_UNIFORMS; i++) fragment->uniforms[i].Set(static_cast<float*>(buffer), values[i], 4);
				}
				memcpy(told.fragment, values, sizeof(values));
				told.fragmentUniforms = true;
			}
		}
		int r = kind == KIND_BOXES ? sceGxmDrawInstanced(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, m_boxTables->indices, indices, BOX_INDICES) :
		                             sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, list ? list : data.indices + firstIndex / 2, indices);
		for(int i = 1; i < g_hostLayers && key.blend && target->width >= 512 && kind == KIND_CPU; i++) sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, list ? list : data.indices + firstIndex / 2, indices);
		if(r < 0) HostLog("[GS] draw: %08X (%u)", r, kind);
		m_stats.draws++;
		if(!same)
		{
			last.key = key, last.fixedBlend = fixedBlend, last.fragment = fragment, last.program = program;
			last.mask = pass.mask, last.depthWrite = pass.depth;
			last.texKey = texKey, last.width = target->width, last.bottom = y1, last.state = m_state;
		}
		last.valid = passCount == 1 && !colorOnly;
		m_last = last.valid ? &last : nullptr;
		m_lastTexWidth = texWidth, m_lastTexHeight = texHeight, m_lastScale[0] = scale[0], m_lastScale[1] = scale[1], m_lastPartS = partS, m_lastPartT = partT;
	}
	m_stats.vertices += vertices;
	m_drawCallCount++;
	m_drawnSincePresent = true;
	target->drawnAt = m_drawCallCount;
	target->isNews = true;
	target->usedAt = ++m_uses;
	if(depth && (depthTest || depthWrite)) depth->usedAt = m_uses;
}

//--------------------------------------------------------------- primitives

inline uint16 CGSH_Gxm::PushVertex(const VERTEX& v, uint32 color)
{
	// one block of stores, in order: this memory is not cached
	uint16x4_t position = vcreate_u16(v.position);
	float32x2_t xy = vcvt_n_f32_u32(vget_low_u32(vmovl_u16(position)), 4); // 12.4
	xy = vsub_f32(xy, vset_lane_f32(m_offsetY, vdup_n_f32(m_offsetX), 1));
	float32x2_t z = vcvt_f32_u32(vreinterpret_u32_u16(position));
	uint32x2_t zc = vset_lane_u32(color, vrev64_u32(vreinterpret_u32_f32(z)), 1);
	float32x2_t st;
	uint32x2_t qf;
	if(m_useUV)
	{
		uint16x4_t uv = vand_u16(vcreate_u16(v.uv), vdup_n_u16(0x3FFF));
		st = vcvt_n_f32_u32(vget_low_u32(vmovl_u16(uv)), 4);
		st = vmul_f32(st, vset_lane_f32(m_texelH, vdup_n_f32(m_texelW), 1));
		qf = vdup_n_u32(0x3F800000);
	}
	else
	{
		st = vcreate_f32(v.st);
		qf = vdup_n_u32(static_cast<uint32>(v.rgbaq >> 32));
	}
	qf = vset_lane_u32(0xFF - v.fog, qf, 1);
	auto out = reinterpret_cast<uint32*>(m_frames[m_frameNumber % FRAMES].vertices + m_vertexPos);
	vst1q_u32(out, vcombine_u32(vreinterpret_u32_f32(xy), zc));
	vst1q_u32(out + 4, vcombine_u32(vreinterpret_u32_f32(st), qf));
	vst1_lane_f32(&m_box.y1, vmax_f32(vdup_lane_f32(xy, 1), vld1_dup_f32(&m_box.y1)), 0);
	m_vertexPos += sizeof(VTX);
	return static_cast<uint16>(m_batchVertices++);
}

void CGSH_Gxm::PushSprite()
{
	// two corners, colour, depth and fog of the second
	VERTEX a = *m_vtx[0], b = *m_vtx[1];
	auto prim = make_convertible<PRMODE>(m_primMode);
	uint32 qa = static_cast<uint32>(a.rgbaq >> 32), qb = static_cast<uint32>(b.rgbaq >> 32);
	if(!prim.nUseUV)
	{
		// each corner has its own Q: divide here, the shader's Q is 1
		auto divide = [](uint64 st, uint32 q) {
			float f[2], fq;
			memcpy(f, &st, 8);
			memcpy(&fq, &q, 4);
			if(fq == 0) fq = 1;
			f[0] /= fq;
			f[1] /= fq;
			memcpy(&st, f, 8);
			return st;
		};
		a.st = divide(a.st, qa);
		b.st = divide(b.st, qb);
	}
	uint64 color = (b.rgbaq & 0xFFFFFFFFu) | 0x3F80000000000000ULL;
	VERTEX c[4];
	for(int i = 0; i < 4; i++)
	{
		const VERTEX &h = i & 1 ? b : a, &v = i & 2 ? b : a;
		c[i].position = (h.position & 0xFFFFu) | (v.position & 0xFFFF0000u) | (b.position & 0xFFFFFFFF00000000ULL);
		c[i].uv = (h.uv & 0xFFFFu) | (v.uv & 0xFFFF0000u);
		c[i].st = (h.st & 0xFFFFFFFFu) | (v.st & 0xFFFFFFFF00000000ULL);
		c[i].rgbaq = color;
		c[i].fog = b.fog;
	}
	const uint32 z = static_cast<uint32>(b.position >> 32);
	if(!m_batchIndices) m_box.sprites = m_box.uniform = true, m_box.color = static_cast<uint32>(color), m_box.z = z;
	if(m_box.sprites)
	{
		if(m_box.color != static_cast<uint32>(color) || m_box.z != z) m_box.uniform = false;
		XYZ p, q;
		p <<= a.position;
		q <<= b.position;
		float x0 = p.GetX() - m_offsetX, y0 = p.GetY() - m_offsetY, x1 = q.GetX() - m_offsetX, y1 = q.GetY() - m_offsetY;
		m_box.x0 = std::min(m_box.x0, std::min(x0, x1));
		m_box.x1 = std::max(m_box.x1, std::max(x0, x1));
		m_box.y0 = std::min(m_box.y0, std::min(y0, y1));
		m_box.area += std::fabs((x1 - x0) * (y1 - y0));
	}
	uint16 i0 = PushVertex(c[0], static_cast<uint32>(color));
	for(int i = 1; i < 4; i++) PushVertex(c[i], static_cast<uint32>(color));
	auto idx = reinterpret_cast<uint16*>(reinterpret_cast<uint8*>(m_frames[m_frameNumber % FRAMES].indices) + m_indexPos);
	const uint16 order[6] = {0, 1, 2, 2, 1, 3};
	for(int i = 0; i < 6; i++) idx[i] = i0 + order[i];
	m_indexPos += 12;
	m_batchIndices += 6;
}

void CGSH_Gxm::PushLine()
{
	// a quad one GS pixel wide along the line's minor axis
	m_box.sprites = false;
	XYZ a, b;
	a <<= m_vtx[0]->position;
	b <<= m_vtx[1]->position;
	int dx = std::abs(static_cast<int>(a.nX) - static_cast<int>(b.nX)), dy = std::abs(static_cast<int>(a.nY) - static_cast<int>(b.nY));
	uint16 i0 = 0;
	for(int i = 0; i < 4; i++)
	{
		VERTEX v = *m_vtx[i & 1];
		XYZ p;
		p <<= v.position;
		int d = i & 2 ? 8 : -8; // half a pixel, 12.4
		if(dx >= dy) p.nY = std::min(std::max(static_cast<int>(p.nY) + d, 0), 0xFFFF);
		else p.nX = std::min(std::max(static_cast<int>(p.nX) + d, 0), 0xFFFF);
		v.position = p;
		uint16 n = PushVertex(v, static_cast<uint32>(v.rgbaq));
		if(i == 0) i0 = n;
	}
	auto idx = reinterpret_cast<uint16*>(reinterpret_cast<uint8*>(m_frames[m_frameNumber % FRAMES].indices) + m_indexPos);
	const uint16 order[6] = {0, 1, 2, 2, 1, 3};
	for(int i = 0; i < 6; i++) idx[i] = i0 + order[i];
	m_indexPos += 12;
	m_batchIndices += 6;
}

// a vertex was added: draw the primitive if it is complete
inline void CGSH_Gxm::Assemble(bool draw)
{
	static const uint8 need[8] = {1, 2, 2, 3, 3, 3, 2, 0};
	if(m_vtxCount < need[m_primType & 7]) return;

	if(draw && m_drawEnabled && m_ready)
	{
		if(m_stateDirty || !m_state.valid) UpdateState();
		if(m_converting)
		{
			if(m_primType == PRIM_SPRITE) ConvertSprite();
		}
		else
		{
			NeedCpuBatch();
			if(m_vertexPos + 4 * sizeof(VTX) > VERTEX_BYTES || m_indexPos + 16 > INDEX_BYTES)
			{
				auto state = m_state;
				Flush();
				RingFull();
				m_state = state;
				m_batchVertex = m_batchIndex = 0;
			}
			else if(m_batchVertices > 65000)
				Flush();
			switch(m_primType)
			{
			case PRIM_TRIANGLE:
			case PRIM_TRIANGLESTRIP:
			case PRIM_TRIANGLEFAN:
			{
				auto prim = make_convertible<PRMODE>(m_primMode);
				uint16 n[3];
				m_box.sprites = false;
				for(int i = 0; i < 3; i++)
				{
					auto& p = *m_vtx[i];
					if(!prim.nShading)
					{
						n[i] = PushVertex(p, static_cast<uint32>(m_vtx[2]->rgbaq));
						continue;
					}
					if(p.serial != m_shareSerial) p.serial = m_shareSerial, p.index = PushVertex(p, static_cast<uint32>(p.rgbaq));
					n[i] = p.index;
				}
				auto idx = reinterpret_cast<uint16*>(reinterpret_cast<uint8*>(m_frames[m_frameNumber % FRAMES].indices) + m_indexPos);
				for(int i = 0; i < 3; i++) idx[i] = n[i];
				m_indexPos += 6;
				m_batchIndices += 3;
				break;
			}
			case PRIM_SPRITE:
				PushSprite();
				break;
			case PRIM_LINE:
			case PRIM_LINESTRIP:
				PushLine();
				break;
			}
		}
	}

	switch(m_primType)
	{
	case PRIM_LINESTRIP:
		std::swap(m_vtx[0], m_vtx[1]);
		m_vtxCount = 1;
		break;
	case PRIM_TRIANGLESTRIP:
	{
		auto oldest = m_vtx[0];
		m_vtx[0] = m_vtx[1];
		m_vtx[1] = m_vtx[2];
		m_vtx[2] = oldest;
		m_vtxCount = 2;
		break;
	}
	case PRIM_TRIANGLEFAN:
		std::swap(m_vtx[1], m_vtx[2]);
		m_vtxCount = 2;
		break;
	default:
		m_vtxCount = 0;
		break;
	}
}

void CGSH_Gxm::VertexKick(uint8 reg, uint64 value)
{
	if((m_primType & 7) == 7) return;
	bool fogged = reg == GS_REG_XYZF2 || reg == GS_REG_XYZF3;

	auto& v = *m_vtx[m_vtxCount++];
	v.serial = 0;
	v.position = fogged ? value & 0x00FFFFFFFFFFFFFFULL : value;
	v.rgbaq = m_nReg[GS_REG_RGBAQ];
	v.uv = m_nReg[GS_REG_UV];
	v.st = m_nReg[GS_REG_ST];
	v.fog = static_cast<uint8>((fogged ? value : m_nReg[GS_REG_FOG]) >> 56);
	Assemble(reg == GS_REG_XYZ2 || reg == GS_REG_XYZF2);
}

// A triangle strip that starts with this packet: nearly all that the game draws.
// Same result as Assemble for each vertex; false: nothing was done.
bool CGSH_Gxm::PackedStrip(const PACKED_VERTEX* p, uint32 count)
{
	if(m_primType != PRIM_TRIANGLESTRIP || m_vtxCount || count < 3 || !m_drawEnabled || !m_ready) return false;
	const PACKED_VERTEX* end = p + count;
	const PACKED_VERTEX* v = p + 2;
	while(v != end && (v->noDraw & 0x8000)) v++;
	uint32 fog = static_cast<uint8>(m_nReg[GS_REG_FOG] >> 56);
	int32 ia = -1, ib = -1; // places of the last two vertices among the batch's, if they are there
	if(v != end)
	{
		if(m_stateDirty || !m_state.valid) UpdateState();
		if(m_converting || m_useUV || !make_convertible<PRMODE>(m_primMode).nShading) return false;
		if(m_vertexPos + count * sizeof(VTX) > VERTEX_BYTES || m_indexPos + count * 6 + 16 > INDEX_BYTES || m_batchVertices + count > 65000) return false;
		NeedCpuBatch();
		auto& frame = m_frames[m_frameNumber % FRAMES];
		auto out = reinterpret_cast<uint32*>(frame.vertices + m_vertexPos);
		auto idx = reinterpret_cast<uint16*>(reinterpret_cast<uint8*>(frame.indices) + m_indexPos);
		const auto outStart = out;
		const auto idxStart = idx;
		const float32x4_t scale = {1 / 16.0f, 1 / 16.0f, 1, 1}, offset = {m_offsetX, m_offsetY, 0, 0};
		const uint32x2_t fogs = vdup_n_u32(0xFF - fog);
		float32x4_t most = vdupq_n_f32(m_box.y1);
		int32 next = m_batchVertices;
		// one block of stores, in order: this memory is not cached
		auto push = [&](const PACKED_VERTEX* from) __attribute__((always_inline)) {
			uint32x4_t q0 = vld1q_u32(reinterpret_cast<const uint32*>(&from->st));
			uint32x2_t position = vld1_u32(reinterpret_cast<const uint32*>(&from->position));
			uint32x4_t xyz = vcombine_u32(vget_low_u32(vmovl_u16(vreinterpret_u16_u32(position))), vrev64_u32(position));
			float32x4_t f = vsubq_f32(vmulq_f32(vcvtq_f32_u32(xyz), scale), offset);
			most = vmaxq_f32(most, f);
			uint32x2_t rgbaq = vget_high_u32(q0);
			vst1q_u32(out, vcombine_u32(vreinterpret_u32_f32(vget_low_f32(f)), vzip_u32(vreinterpret_u32_f32(vget_high_f32(f)), rgbaq).val[0]));
			vst1q_u32(out + 4, vcombine_u32(vget_low_u32(q0), vext_u32(rgbaq, fogs, 1)));
			out += 8;
			return next++;
		};
		for(; v != end; v++)
		{
			__builtin_prefetch(v + 5);
			int32 ic = -1;
			if(!(v->noDraw & 0x8000))
			{
				if(ia < 0) ia = push(v - 2);
				if(ib < 0) ib = push(v - 1);
				ic = push(v);
				idx[0] = static_cast<uint16>(ia), idx[1] = static_cast<uint16>(ib), idx[2] = static_cast<uint16>(ic);
				idx += 3;
			}
			ia = ib, ib = ic;
		}
		m_box.sprites = false;
		vst1q_lane_f32(&m_box.y1, most, 1);
		m_vertexPos += (out - outStart) * 4;
		m_indexPos += (idx - idxStart) * 2;
		m_batchIndices += idx - idxStart;
		m_batchVertices = next;
	}
	// the strip may go on in the next packet
	for(int i = 0; i < 2; i++)
	{
		auto& from = end[i - 2];
		auto& to = *m_vtx[i];
		int32 index = i ? ib : ia;
		to.position = from.position, to.rgbaq = from.rgbaq, to.st = from.st, to.uv = m_nReg[GS_REG_UV], to.fog = fog;
		to.serial = index < 0 ? 0 : m_shareSerial;
		to.index = static_cast<uint16>(index);
	}
	m_vtxCount = 2;
	return true;
}

// the batch being built has vertices of the other kind
inline void CGSH_Gxm::NeedCpuBatch()
{
	if(m_batchKind != KIND_CPU) Flush();
}

// Vertices that other threads wrote: in the batch being built if they can be, or in a new one. first: the number of the first one there
bool CGSH_Gxm::NewGpuBatch(uint32 kind, const void* vertices, uint32 count, uint32 stride, uint32 slot, uint32& first)
{
	const uint32 fog = static_cast<uint8>(m_nReg[GS_REG_FOG] >> 56);
	if(m_indexPos + count * 6 + 32 > INDEX_BYTES)
	{
		auto state = m_state;
		Flush();
		RingFull();
		m_state = state;
		m_batchVertex = m_batchIndex = 0;
	}
	const ptrdiff_t bytes = static_cast<const uint8*>(vertices) - static_cast<const uint8*>(m_batchFrom);
	const bool goesOn = m_batchKind == kind && !m_batchList && (kind < KIND_BOXES || kind >= KIND_BUILDING) && bytes >= 0 && bytes + count * stride <= 65535 * stride && fog == m_batchFog && slot == m_batchSlot && m_offsetX == m_batchOffsetX && m_offsetY == m_batchOffsetY;
	if(goesOn)
	{
		first = static_cast<uint32>(bytes) / stride;
		return false;
	}
	if(m_batchIndices) Flush();
	m_batchKind = kind, m_batchFrom = vertices, m_batchSlot = slot, m_batchFog = fog, m_batchOffsetX = m_offsetX, m_batchOffsetY = m_offsetY;
	first = 0;
	return true;
}

// The three corners of each triangle that four bits ask for, from the number of the first bit's vertex
struct CORNERS
{
	struct { uint16 at[12]; uint16 count, none[3]; } of[16] = {};
	constexpr CORNERS()
	{
		for(int bits = 0; bits < 16; bits++)
			for(int b = 0; b < 4; b++)
				if(bits >> b & 1)
					for(int k = 0; k < 3; k++) of[bits].at[of[bits].count++] = static_cast<uint16>(b - 2 + k);
	}
};
alignas(32) static constexpr CORNERS g_corners;

// The corners of the triangles, from idx on: sixteen more numbers may be written
static inline uint16* WriteCorners(uint16* idx, const uint32* triangles, uint32 words, uint32 first)
{
	const uint16x8_t four = vdupq_n_u16(4);
	for(uint32 i = 0; i < words; i++)
	{
		uint16x8_t base = vdupq_n_u16(static_cast<uint16>(first + i * 32));
		for(uint32 bits = triangles[i]; bits; bits >>= 4, base = vaddq_u16(base, four))
		{
			auto& c = g_corners.of[bits & 15];
			vst1q_u16(idx, vaddq_u16(vld1q_u16(c.at), base));
			vst1_u16(idx + 8, vadd_u16(vld1_u16(c.at + 8), vget_low_u16(base)));
			idx += c.count;
		}
	}
	return idx;
}

const CGSH_Gxm::INDEX_LIST* CGSH_Gxm::FindIndexList(const uint32* triangles, uint32 words)
{
	if(words > 16 || !m_indexAreas[0] || !g_hostIndexLists) return nullptr;
	uint32 hash = words;
	for(uint32 i = 0; i < words; i++) hash = (hash ^ triangles[i]) * 0x9E3779B1u, hash ^= hash >> 15;
	auto places = &m_indexLists[hash % (INDEX_LISTS / 2) * 2];
	for(int k = 0; k < 2; k++)
	{
		auto& l = places[k];
		if(l.words != words) continue;
		uint32 differs = 0;
		for(uint32 i = 0; i < words; i++) differs |= l.bits[i] ^ triangles[i];
		if(differs) continue;
		l.lastUse = m_frameNumber;
		m_indexAreaUse[(l.at - m_indexAreas[0]) * 2 / INDEX_AREA] = m_frameNumber;
		m_stats.listsReady++;
		return &l;
	}
	// kept from the second time on: some lose the triangles that turn their back, and are never the same twice
	auto& seen = m_indexSeen[(hash >> 11) % m_indexSeen.size()];
	if(seen != hash) return seen = hash, m_stats.listsNew++, nullptr;
	alignas(16) uint16 made[16 * 32 * 3 + 16];
	const uint32 count = WriteCorners(made, triangles, words, 0) - made, bytes = (count * 2 + 15) & ~15u;
	if(m_indexAreaUsed + bytes > INDEX_AREA)
	{
		const uint32 next = (m_indexArea + 1) % INDEX_AREAS;
		if(m_indexAreaUse[next] && m_indexAreaUse[next] + FRAMES >= m_frameNumber) return m_stats.listsNew++, nullptr; // the GPU may still read it
		for(auto& l : m_indexLists)
			if(l.words && static_cast<uint32>(l.at - m_indexAreas[0]) * 2 / INDEX_AREA == next) l.words = 0;
		m_indexArea = next, m_indexAreaUsed = 0, m_stats.listAreas++;
	}
	auto& l = places[places[0].words && (!places[1].words || places[1].lastUse < places[0].lastUse)];
	l.at = m_indexAreas[m_indexArea] + m_indexAreaUsed / 2, l.words = words, l.count = count, l.lastUse = m_frameNumber;
	memcpy(l.bits, triangles, words * 4);
	memcpy(l.at, made, bytes);
	m_indexAreaUsed += bytes, m_indexAreaUse[m_indexArea] = m_frameNumber;
	m_stats.listsMade++;
	return &l;
}

// The strips are cut in very short pieces: without a branch for each. The numbers are made in the cache, at the same place in 16 bytes
// as where they go, then copied, exactly as many as there are: the memory of the GPU has no cache here, each byte written costs.
inline void CGSH_Gxm::AppendTriangles(const uint32* triangles, uint32 words, uint32 first, bool fan)
{
	enum { AT_ONCE = 8 }; // words
	alignas(16) uint16 made[8 + AT_ONCE * 32 * 3 + 16];
	auto out = reinterpret_cast<uint16*>(reinterpret_cast<uint8*>(m_frames[m_frameNumber % FRAMES].indices) + m_indexPos);
	const auto outStart = out;
	for(uint32 done = 0; done < words; done += AT_ONCE)
	{
		const uint32 shift = reinterpret_cast<uintptr_t>(out) / 2 % 8, end = std::min<uint32>(done + AT_ONCE, words);
		uint16* idx = made + shift;
		if(!fan) idx = WriteCorners(idx, triangles + done, end - done, first + done * 32);
		else for(uint32 i = done; i < end; i++)
			for(uint32 bits = triangles[i]; bits; bits &= bits - 1, idx += 3)
			{
				const uint32 vertex = first + i * 32 + __builtin_ctz(bits);
				idx[0] = static_cast<uint16>(first), idx[1] = static_cast<uint16>(vertex - 1), idx[2] = static_cast<uint16>(vertex);
			}
		const uint16* from = made + shift;
		for(; from != idx && (from - made) % 8; from++) *out++ = *from;
		for(; idx - from >= 16; from += 16, out += 16)
		{
			const uint16x8x2_t v = {{vld1q_u16(from), vld1q_u16(from + 8)}};
			vst1q_u16(out, v.val[0]), vst1q_u16(out + 8, v.val[1]);
		}
		for(; idx - from >= 4; from += 4, out += 4) vst1_u16(out, vld1_u16(from));
		for(; from != idx; from++) *out++ = *from;
	}
	m_indexPos += (out - outStart) * 2;
	m_batchIndices += out - outStart;
}

// Fans of four vertices each, the same triangles as one by one
inline void CGSH_Gxm::AppendQuads(uint32 count, uint32 first)
{
	auto idx = reinterpret_cast<uint16*>(reinterpret_cast<uint8*>(m_frames[m_frameNumber % FRAMES].indices) + m_indexPos);
	for(uint32 i = 0; i < count; i += 4, idx += 6)
	{
		const uint32 v = first + i;
		idx[0] = v, idx[1] = v + 1, idx[2] = v + 2, idx[3] = v, idx[4] = v + 2, idx[5] = v + 3;
	}
	m_indexPos += count / 4 * 12;
	m_batchIndices += count / 4 * 6;
}

// The constants of the meshes that follow in the same stream. A batch may still need the last ones.
void CGSH_Gxm::MeshConstants(const void* constants, uint32 slot)
{
	if(m_batchKind >= KIND_MESH && m_batchSlot == slot) Flush();
	memcpy(&m_meshConstants[slot], constants, sizeof(MESH_CONSTANTS));
	m_meshSerials[slot] = ++m_meshSerial;
}

// Strips whose program the GPU does. The strip never goes on in the next packet: each one of this program has its own PRIM.
bool CGSH_Gxm::DrawGpuMesh(const GPU_MESH& mesh)
{
	const uint32 words = (mesh.count + 31) / 32;
	uint32 any = 0;
	for(uint32 i = 0; i < words; i++) any |= mesh.Triangles()[i];
	if(!any || !m_drawEnabled || !m_ready) return true;
	if(m_stateDirty || !m_state.valid) UpdateState();
	if(m_converting || m_useUV || !make_convertible<PRMODE>(m_primMode).nShading) return false;
	uint32 first = 0;
	static_assert(KIND_MESH + GPU_MESH::LIT_UNSIGNED == KIND_MESH_UNSIGNED && KIND_MESH + GPU_MESH::SCENERY == KIND_SCENE && KIND_MESH + GPU_MESH::BOXES == KIND_BOXES && KIND_MESH + GPU_MESH::PEOPLE == KIND_PEOPLE && BOX_CONSTANTS == BOX_USED && PEOPLE_BONES == GPU_MESH::BONES && PEOPLE_BONES == PEOPLE_MOST * 4);
	static_assert(KIND_MESH + GPU_MESH::BUILDING == KIND_BUILDING && KIND_MESH + GPU_MESH::MIRROR == KIND_MIRROR && BUILDING_CONSTANTS == BUILDING_USED && MIRROR_CONSTANTS == MIRROR_USED);
	const bool isNew = NewGpuBatch(KIND_MESH + mesh.kind, mesh.vertices, mesh.count, mesh.kind >= GPU_MESH::BUILDING ? sizeof(BUILDING_VERTEX) : sizeof(MESH_VERTEX), mesh.slot, first);
	if(mesh.kind == GPU_MESH::PEOPLE) m_batchBones = mesh.Bones(), m_stats.people++;
	if(auto list = isNew ? FindIndexList(mesh.Triangles(), words) : nullptr) m_batchList = list->at, m_batchIndices = list->count;
	else AppendTriangles(mesh.Triangles(), words, first, false);
	m_box.sprites = false;
	m_box.y1 = TARGET_HEIGHT; // not known here
	m_batchVertices += mesh.count;
	m_stats.stripVertices += mesh.count;
	m_stats.meshVertices += mesh.count;
	m_stats.meshes++;
	return true;
}

// Upright boxes (vu1_box.cpp): the corners and their eighteen indices are the same for all. Where the indices would go, what each one
// shows; those that do not are nothing but a point.
bool CGSH_Gxm::DrawGpuBoxes(const GPU_MESH& mesh)
{
	if(!m_drawEnabled || !m_ready) return true;
	if(m_stateDirty || !m_state.valid) UpdateState();
	if(m_converting || m_useUV || !make_convertible<PRMODE>(m_primMode).nShading) return false;
	// from the first one that shows to the last one
	const uint32* codes = mesh.Triangles();
	uint32 from = 0, to = mesh.count;
	while(from < to && !(codes[from / 8] >> (from % 8 * 4) & 15)) from++;
	while(to > from && !(codes[(to - 1) / 8] >> ((to - 1) % 8 * 4) & 15)) to--;
	if(from == to) return true;
	uint32 first = 0;
	NewGpuBatch(KIND_BOXES, reinterpret_cast<const BOX_DATA*>(mesh.vertices) + from, to - from, sizeof(BOX_DATA), mesh.slot, first);
	m_batchIndex = m_indexPos = (m_indexPos + 3) & ~3u;
	auto sides = reinterpret_cast<uint32*>(reinterpret_cast<uint8*>(m_frames[m_frameNumber % FRAMES].indices) + m_indexPos);
	for(uint32 i = from; i < to; i++) memcpy(sides++, &g_boxTables.sides[codes[i / 8] >> (i % 8 * 4) & 15], sizeof(BOX_SIDES));
	m_indexPos += (to - from) * sizeof(BOX_SIDES);
	m_batchIndices += (to - from) * BOX_INDICES;
	m_box.sprites = false;
	m_box.y1 = TARGET_HEIGHT;
	const uint32 vertices = (to - from) * 12;
	m_batchVertices += vertices, m_stats.stripVertices += vertices, m_stats.meshVertices += vertices;
	m_stats.meshes++;
	return true;
}

// The same without the shader
void CGSH_Gxm::CopyBoxes(const GPU_MESH& mesh)
{
	static PACKED_VERTEX copy[64 * 12];
	uint32 count = 0;
	m_stats.meshesCopied++;
	for(uint32 i = 0; i < mesh.count; i++)
	{
		const uint32 code = mesh.Triangles()[i / 8] >> (i % 8 * 4) & 15;
		if(!code) continue;
		BOX_DATA box;
		memcpy(&box, reinterpret_cast<const BOX_DATA*>(mesh.vertices) + i, sizeof(box));
		for(uint32 v = 0; v < 12; v++)
		{
			const auto o = BoxPoint(box, g_boxTables.corners[v], g_boxTables.sides[code], m_meshConstants[mesh.slot].values);
			auto& to = copy[count++];
			const float st[2] = {o.stq[0] * o.stq[2], o.stq[1] * o.stq[2]};
			uint32 color = 0, qBits;
			for(int a = 0; a < 4; a++) color |= (static_cast<uint32>(static_cast<int32>(o.color[a])) & 0xFF) << a * 8;
			memcpy(&to.st, st, 8), memcpy(&qBits, &o.stq[2], 4);
			to.rgbaq = color | static_cast<uint64>(qBits) << 32;
			to.position = static_cast<uint16>(static_cast<int32>(o.place[0])) | static_cast<uint32>(static_cast<uint16>(static_cast<int32>(o.place[1]))) << 16 | static_cast<uint64>(static_cast<uint32>(static_cast<int32>(o.place[2]))) << 32;
			to.noDraw = v & 2 ? 0 : 0x8000;
		}
		if(count == std::size(copy)) PackedVertices(copy, count), count = 0;
	}
	if(count) PackedVertices(copy, count);
}

// Triangles that only count, for the pass of the shadows (ShadowPass). false: this is not that pass, nothing was done
bool CGSH_Gxm::DrawVolumes(const GPU_MESH& mesh)
{
	static_assert(KIND_MESH + GPU_MESH::VOLUMES == KIND_VOLUMES);
	if(!m_drawEnabled || !m_ready) return true;
	if(m_stateDirty || !m_state.valid) UpdateState();
	if(m_converting) return false;
	const auto from = reinterpret_cast<const VOLUME_VERTEX*>(mesh.vertices);
	const bool goesOn = m_batchKind == KIND_VOLUMES && from == static_cast<const VOLUME_VERTEX*>(m_batchFrom) + m_batchIndices && m_batchIndices + mesh.count <= VOLUMES_MOST && m_offsetX == m_batchOffsetX && m_offsetY == m_batchOffsetY;
	if(!goesOn)
	{
		Flush(); // what comes before says which pass this is
		const auto& s = m_shadows;
		auto frame = make_convertible<FRAME>(m_state.frame);
		auto prim = make_convertible<PRMODE>(m_state.prim);
		if((s.stage != SHADOWS::DEPTHS && s.stage != SHADOWS::VOLUMES) || frame.GetWidth() != SHADOW_SIZE || frame.GetBasePtr() != s.base || frame.nPsm != PSMCT24 || prim.nTexture || !prim.nAlpha) return false;
		m_batchKind = KIND_VOLUMES, m_batchFrom = from, m_batchSlot = ~0u, m_batchOffsetX = m_offsetX, m_batchOffsetY = m_offsetY;
	}
	m_batchIndices += mesh.count;
	m_batchVertices += mesh.count;
	m_stats.stripVertices += mesh.count, m_stats.meshVertices += mesh.count;
	m_stats.meshes++;
	return true;
}

// The same as the game sends them
void CGSH_Gxm::CopyVolumes(const GPU_MESH& mesh)
{
	m_stats.meshesCopied++;
	const auto type = m_primType;
	m_primType = PRIM_TRIANGLE, m_vtxCount = 0;
	for(uint32 i = 0; i < mesh.count; i += 3)
	{
		VOLUME_VERTEX v[3];
		memcpy(v, reinterpret_cast<const VOLUME_VERTEX*>(mesh.vertices) + i, sizeof(v));
		const int64 area = static_cast<int64>(v[1].x - v[0].x) * (v[2].y - v[0].y) - static_cast<int64>(v[2].x - v[0].x) * (v[1].y - v[0].y);
		if(!area) continue;
		for(const auto& from : v)
		{
			auto& to = *m_vtx[m_vtxCount++];
			to.serial = 0;
			to.position = from.x | static_cast<uint32>(from.y) << 16 | static_cast<uint64>(static_cast<uint32>(from.z)) << 32;
			to.rgbaq = area > 0 ? 0x80010101 : 0x80FFFFFF;
			to.uv = to.st = 0, to.fog = 0;
			Assemble(true);
		}
	}
	m_primType = type;
}

void CGSH_Gxm::GpuMesh(const GPU_MESH& mesh)
{
	if(mesh.kind == GPU_MESH::VOLUMES)
	{
		if(!DrawVolumes(mesh)) CopyVolumes(mesh);
	}
	else if(mesh.kind == GPU_MESH::BOXES)
	{
		if(!DrawGpuBoxes(mesh)) CopyBoxes(mesh);
	}
	else if(!DrawGpuMesh(mesh))
	{
		// rare: what the shader does, here
		static PACKED_VERTEX copy[VERTEX_AREA_SIZE * 2]; // a kept model can fill an area
		m_stats.meshesCopied++;
		const auto k = m_meshConstants[mesh.slot].values;
		for(uint32 i = 0; i < mesh.count; i++)
		{
			copy[i].noDraw = (mesh.Triangles()[i / 32] >> (i % 32) & 1) ? 0 : 0x8000;
			if(mesh.kind == GPU_MESH::SCENERY || mesh.kind >= GPU_MESH::PEOPLE)
			{
				SCENE_VERTEX vertex;
				BUILDING_VERTEX wall;
				if(mesh.kind >= GPU_MESH::BUILDING) memcpy(&wall, reinterpret_cast<const BUILDING_VERTEX*>(mesh.vertices) + i, sizeof(wall));
				else memcpy(&vertex, &mesh.vertices[i], sizeof(vertex));
				const auto o = mesh.kind == GPU_MESH::BUILDING ? BuildingPoint(wall, k) : mesh.kind == GPU_MESH::MIRROR ? MirrorPoint(wall, k) : mesh.kind == GPU_MESH::PEOPLE ? PeoplePoint(vertex, k, static_cast<const float(*)[4]>(mesh.Bones())) : ScenePoint(vertex, k);
				const float st[2] = {o.stq[0] * o.stq[2], o.stq[1] * o.stq[2]};
				uint32 color = 0, qBits;
				for(int a = 0; a < 4; a++) color |= (static_cast<uint32>(static_cast<int32>(o.color[a])) & 0xFF) << a * 8;
				memcpy(&copy[i].st, st, 8), memcpy(&qBits, &o.stq[2], 4);
				copy[i].rgbaq = color | static_cast<uint64>(qBits) << 32;
				copy[i].position = static_cast<uint16>(static_cast<int32>(o.place[0])) | static_cast<uint32>(static_cast<uint16>(static_cast<int32>(o.place[1]))) << 16 | static_cast<uint64>(static_cast<uint32>(static_cast<int32>(o.place[2]))) << 32;
				continue;
			}
			MESH_VERTEX from;
			memcpy(&from, &mesh.vertices[i], sizeof(from));
			float p[3], cl[4], N[3], L[4], n[3] = {from.normalX * k[0][2] - 1, from.normalY * k[0][2] - 1, from.normalZ * k[0][2] - 1};
			for(int a = 0; a < 3; a++) p[a] = (mesh.kind == GPU_MESH::LIT_UNSIGNED ? from.position[a] : static_cast<int16>(from.position[a])) * k[0][0];
			const float y = p[1] + k[1][2], t0 = std::min(y, k[1][0]), t1 = std::min(std::max(y, k[1][0]), k[1][1]) - k[1][0];
			for(int a = 0; a < 4; a++) cl[a] = k[2][a] * p[0] + k[3][a] * p[1] + k[4][a] * p[2] + k[5][a];
			for(int a = 0; a < 3; a++) N[a] = k[6][a] * n[0] + k[7][a] * n[1] + k[8][a] * n[2];
			for(int a = 0; a < 4; a++) L[a] = std::max(k[9][a] * N[0] + k[10][a] * N[1] + k[11][a] * N[2], 0.0f);
			const float away[2] = {p[0] - k[20][0], p[2] - k[20][1]};
			const float fade = std::min(std::max((sqrtf(away[0] * away[0] + away[1] * away[1]) - k[20][2]) * k[20][3], 0.0f), k[21][0]);
			uint32 color = static_cast<uint32>(k[19][3] + floorf(fade)) << 24;
			for(int a = 0; a < 3; a++)
			{
				float c = k[12][a] + k[13][a] * t0 + k[14][a] * t1 + k[15][a] * L[0] + k[16][a] * L[1] + k[17][a] * L[2] + k[18][a] * L[3] + k[19][a];
				color |= static_cast<uint32>(std::min(std::max(c * from.color[a], 0.0f), k[1][3])) << a * 8;
			}
			const float q = 1 / cl[3], st[2] = {static_cast<int16>(from.st[0]) * k[0][1] * q, static_cast<int16>(from.st[1]) * k[0][1] * q};
			uint32 qBits;
			memcpy(&copy[i].st, st, 8);
			memcpy(&qBits, &q, 4);
			copy[i].rgbaq = color | static_cast<uint64>(qBits) << 32;
			copy[i].position = static_cast<uint16>(static_cast<int32>(cl[0] * q * 16)) | static_cast<uint32>(static_cast<uint16>(static_cast<int32>(cl[1] * q * 16))) << 16 | static_cast<uint64>(static_cast<uint32>(static_cast<int32>(cl[2] * q * k[0][3]))) << 32;
		}
		PackedVertices(copy, mesh.count);
	}
	m_vtxCount = 0;
}

// A strip or a fan whose vertices the GPU reads where the geometry's threads wrote them: only the indices are made here.
// Same result as PackedStrip. false: nothing was done.
#ifdef CULLSTAT
void (*g_cullReport)() = nullptr;
#endif
bool CGSH_Gxm::DrawGpuStrip(const GPU_STRIP& strip)
{
	if(m_primType != (strip.fan ? PRIM_TRIANGLEFAN : PRIM_TRIANGLESTRIP) || m_vtxCount) return false;
	const uint32* triangles = strip.Triangles();
	const uint32 words = (strip.count + 31) / 32, fog = static_cast<uint8>(m_nReg[GS_REG_FOG] >> 56);
	const bool quads = strip.fan == 2;
	uint32 any = quads;
	if(!quads) for(uint32 i = 0; i < words; i++) any |= triangles[i];
#ifdef CULLSTAT
	{
		// what of the strips cannot show, by program: no triangle, all out of the scissor on one side, triangles out of it or empty
		extern const char* Sm2ProgramName(uint32);
		struct COUNTS { uint64 strips, vertices, none, outside, guard, triangles, trianglesOut, empty; };
		static std::map<std::string, COUNTS> counts;
		static auto report = []() { COUNTS all = {}; for(int turn = 0; turn < 2; turn++) for(auto& c : counts) { auto& n = turn ? all : c.second; if(!turn) { for(int k = 0; k < 8; k++) (&all.strips)[k] += (&n.strips)[k]; if(n.vertices < 20000) continue; }
			fprintf(stderr, "[CULL] %-24s %7llu strips %8llu vertices | none %4.1f %% | box outside %4.1f %% | triangles %8llu: outside %4.1f %%, empty %4.1f %%\n", turn ? "ALL" : c.first.c_str(), n.strips, n.vertices, n.none * 100.0 / n.vertices, n.outside * 100.0 / n.vertices, n.triangles, n.trianglesOut * 100.0 / std::max<uint64>(1, n.triangles), n.empty * 100.0 / std::max<uint64>(1, n.triangles)); if(turn) break; } };
		g_cullReport = report;
		if(m_drawEnabled && m_ready)
		{
			auto& n = counts[Sm2ProgramName(strip.last[0].noDraw >> 16)];
			n.strips++, n.vertices += strip.count;
			auto scissor = make_convertible<SCISSOR>(m_nReg[GS_REG_SCISSOR_1 + ((m_nReg[GS_REG_PRIM] >> 9) & 1)]);
			auto offset = make_convertible<XYOFFSET>(m_nReg[GS_REG_XYOFFSET_1 + ((m_nReg[GS_REG_PRIM] >> 9) & 1)]);
			int x0 = offset.nOffsetX + scissor.scax0 * 16, x1 = offset.nOffsetX + scissor.scax1 * 16 + 16, y0 = offset.nOffsetY + scissor.scay0 * 16, y1 = offset.nOffsetY + scissor.scay1 * 16 + 16;
			auto code = [&](const GPU_VERTEX& v) { return (v.x <= x0) | (v.x >= x1) << 1 | (v.y <= y0) << 2 | (v.y >= y1) << 3; };
			if(!any) n.none += strip.count;
			int all = 15;
			for(uint32 i = 2; i < strip.count; i++)
			{
				if(!(triangles[i / 32] >> (i % 32) & 1)) continue;
				auto &a = strip.vertices[strip.fan ? 0 : i - 2], &b = strip.vertices[i - 1], &c = strip.vertices[i];
				int out = code(a) & code(b) & code(c);
				all &= code(a) & code(b) & code(c);
				n.triangles++;
				if(out) n.trianglesOut++;
				else if((b.x - a.x) * (c.y - a.y) == (c.x - a.x) * (b.y - a.y)) n.empty++;
			}
			if(any && all) n.outside += strip.count;
		}
	}
#endif
	if(any && m_drawEnabled && m_ready)
	{
		if(m_stateDirty || !m_state.valid) UpdateState();
		if(m_converting) return m_stats.stripsConverted++, false;
		if(m_useUV) return m_stats.stripsUv++, false;
		if(!make_convertible<PRMODE>(m_primMode).nShading) return m_stats.stripsFlat++, false;
		uint32 first = 0;
		NewGpuBatch(KIND_STRIPS, strip.vertices, strip.count, sizeof(GPU_VERTEX), 0, first);
		if(quads) AppendQuads(strip.count, first);
		else AppendTriangles(triangles, words, first, strip.fan);
		m_box.sprites = false;
		m_box.y1 = std::max(m_box.y1, strip.maxY / 16.0f - m_offsetY);
		m_batchVertices += strip.count;
		m_stats.stripVertices += strip.count;
	}
	// the strip may go on in the next packet
	for(int i = 0; i < 2; i++)
	{
		auto& from = strip.last[i];
		auto& to = *m_vtx[i];
		to.position = from.position, to.rgbaq = from.rgbaq, to.st = from.st, to.uv = m_nReg[GS_REG_UV], to.fog = fog;
		to.serial = 0;
	}
	m_vtxCount = 2;
	return true;
}

void CGSH_Gxm::GpuStrip(const GPU_STRIP& strip)
{
	if(!DrawGpuStrip(strip))
	{
		// rare: this memory is slow to read
		static PACKED_VERTEX copy[VERTEX_AREA_SIZE];
		m_stats.stripsCopied++;
		for(uint32 i = 0; i < strip.count; i++)
		{
			GPU_VERTEX from;
			memcpy(&from, &strip.vertices[i], sizeof(from));
			memcpy(&copy[i].st, &from.s, 8);
			uint32 q;
			memcpy(&q, &from.q, 4);
			copy[i].rgbaq = from.rgba | static_cast<uint64>(q) << 32;
			copy[i].position = from.x | static_cast<uint32>(from.y) << 16 | static_cast<uint64>(from.z[0] | static_cast<uint32>(from.z[1]) << 16) << 32;
			copy[i].noDraw = from.noDraw;
		}
		if(strip.fan == 2)
		{
			for(uint32 i = 0; i < strip.count; i += 4) m_vtxCount = 0, PackedVertices(copy + i, 4);
		}
		else PackedVertices(copy, strip.count);
		return;
	}
	auto& last = strip.last[1];
	m_nReg[GS_REG_ST] = last.st;
	m_nReg[GS_REG_RGBAQ] = last.rgbaq;
	m_nReg[(last.noDraw & 0x8000) ? GS_REG_XYZ3 : GS_REG_XYZ2] = last.position;
}

// the vertices of a packet, see CGSHandler::WritePackedVertices
void CGSH_Gxm::PackedVertices(const PACKED_VERTEX* p, uint32 count)
{
	HOST_ZONE zone(HOST_GS, GS_VERTICES);
	if(!count) return;
	if((m_primType & 7) != 7 && !PackedStrip(p, count))
	{
		uint64 uv = m_nReg[GS_REG_UV];
		uint8 fog = static_cast<uint8>(m_nReg[GS_REG_FOG] >> 56);
		for(uint32 i = 0; i < count; i++)
		{
			auto& v = *m_vtx[m_vtxCount++];
			v.serial = 0;
			v.position = p[i].position;
			v.rgbaq = p[i].rgbaq;
			v.st = p[i].st;
			v.uv = uv;
			v.fog = fog;
			Assemble(!(p[i].noDraw & 0x8000));
		}
	}
	auto& last = p[count - 1];
	m_nReg[GS_REG_ST] = last.st;
	m_nReg[GS_REG_RGBAQ] = last.rgbaq;
	m_nReg[(last.noDraw & 0x8000) ? GS_REG_XYZ3 : GS_REG_XYZ2] = last.position;
}

void CGSH_Gxm::WriteRegisterImpl(uint8 reg, uint64 value)
{
	if(g_hostTrace && (reg == GS_REG_TEX0_1 || reg == GS_REG_TEX0_2)) HostLog("[TRACE] tex0 %02X %08X%08X", static_cast<unsigned>(reg), static_cast<unsigned>(value >> 32), static_cast<unsigned>(value));
	switch(reg)
	{
	case GS_REG_TEX0_1:
	case GS_REG_TEX0_2:
	case GS_REG_TEX2_1:
	case GS_REG_TEX2_2:
		// a load of the palette buffer changes the batch being built (see SyncCLUT)
		if(!g_hostPalettes && (value >> 61) && m_batchIndices)
		{
			Flush();
			m_state.valid = false;
		}
		break;
	}
	m_stateDirty = true;
	CGSHandler::WriteRegisterImpl(reg, value);
	switch(reg)
	{
	case GS_REG_PRIM:
		m_primType = value & 7;
		m_vtxCount = 0;
		break;
	case GS_REG_XYZ2:
	case GS_REG_XYZ3:
	case GS_REG_XYZF2:
	case GS_REG_XYZF3:
		VertexKick(reg, value);
		break;
	}
}

// what most of the writes ask for: to be kept, or a new state when the value is a new one
enum WRITE_KIND : uint8 { WRITE_OTHER, WRITE_KEEP, WRITE_STATE, WRITE_PRIM };
struct WRITE_KINDS
{
	uint8 of[CGSHandler::REGISTER_MAX] = {};
	constexpr WRITE_KINDS()
	{
		for(int r : {GS_REG_RGBAQ, GS_REG_ST, GS_REG_FOG}) of[r] = WRITE_KEEP;
		for(int r : {GS_REG_CLAMP_1, GS_REG_CLAMP_2, GS_REG_TEX1_1, GS_REG_TEX1_2, GS_REG_XYOFFSET_1, GS_REG_XYOFFSET_2, GS_REG_PRMODECONT, GS_REG_PRMODE, GS_REG_TEXA, GS_REG_FOGCOL,
		             GS_REG_SCISSOR_1, GS_REG_SCISSOR_2, GS_REG_ALPHA_1, GS_REG_ALPHA_2, GS_REG_TEST_1, GS_REG_TEST_2, GS_REG_FRAME_1, GS_REG_FRAME_2, GS_REG_ZBUF_1, GS_REG_ZBUF_2}) of[r] = WRITE_STATE;
		of[GS_REG_PRIM] = WRITE_PRIM;
	}
};
static constexpr WRITE_KINDS g_writeKinds;

// a packet of register writes: ten thousand for a picture
void CGSH_Gxm::SubmitWriteBufferImpl(const RegisterWrite* write, const RegisterWrite* end)
{
	for(; write != end; write++)
	{
		__builtin_prefetch(write + 6); // written by another core
		uint32 reg = write->first & (REGISTER_MAX - 1);
		uint64 value = write->second;
		const uint32 kind = g_writeKinds.of[reg];
		if(kind != WRITE_OTHER)
		{
			auto& now = m_nReg[reg];
			if(kind == WRITE_KEEP)
			{
				now = value;
				continue;
			}
			if(now == value && (kind == WRITE_STATE || m_primType == (value & 7)))
			{
				if(kind == WRITE_PRIM) m_vtxCount = 0;
				continue;
			}
			if(kind == WRITE_STATE)
			{
				now = value;
				m_stateDirty = true;
				continue;
			}
		}
		switch(reg)
		{
		case GS_REG_UV:
			if(m_primType == PRIM_SPRITE && !m_vtxCount)
				if(auto next = ConvertRun(write, end); next != write)
				{
					write = next - 1;
					break;
				}
			m_nReg[reg] = value;
			break;
		case GS_REG_XYZ2:
		case GS_REG_XYZ3:
		case GS_REG_XYZF2:
		case GS_REG_XYZF3:
			m_nReg[reg] = value;
			VertexKick(reg, value);
			break;
		case GS_REG_TEXFLUSH:
			break;
		case GS_REG_PACKED_VERTICES:
			PackedVertices(reinterpret_cast<const PACKED_VERTEX*>(write + 1), static_cast<uint32>(value));
			write += static_cast<uint32>(value) * 2;
			break;
		case GS_REG_GPU_STRIP:
		{
			HOST_ZONE zone(HOST_GS, GS_VERTICES);
			GpuStrip(*reinterpret_cast<const GPU_STRIP*>(write + 1));
			write += static_cast<uint32>(value);
			break;
		}
		case GS_REG_GPU_MESH:
		{
			HOST_ZONE zone(HOST_GS, GS_VERTICES);
			GpuMesh(*reinterpret_cast<const GPU_MESH*>(write + 1));
			write += static_cast<uint32>(value);
			break;
		}
		case GS_REG_KNOWN_IMAGE:
			KnownImage(*reinterpret_cast<const KNOWN_IMAGE*>(write + 1));
			write += static_cast<uint32>(value);
			break;
		case GS_REG_MESH_CONSTANTS:
			MeshConstants(write + 1, static_cast<uint32>(value >> 32) & 1);
			write += static_cast<uint32>(value);
			break;
		case GS_REG_VERTEX_AREA_END:
			m_usedVertexAreas.emplace_back(reinterpret_cast<GPU_VERTEX*>(static_cast<uintptr_t>(value)), m_frameNumber);
			break;
		default: // a new GS_REG_PRIM too
			CGSH_Gxm::WriteRegisterImpl(reg, value);
			break;
		}
	}
	m_regsDirty = true;
}

//--------------------------------------------------------------- the game's palette conversions, on the CPU

bool CGSH_Gxm::IsConversion() const
{
	auto frame = make_convertible<FRAME>(m_state.frame);
	auto prim = make_convertible<PRMODE>(m_state.prim);
	auto tex0 = make_convertible<TEX0>(m_state.tex0);
	return frame.nWidth == 32 && prim.nTexture && !prim.nAlpha && CGsPixelFormats::IsPsmIDTEX(tex0.nPsm) &&
	       (frame.nPsm == PSMCT32 || frame.nPsm == PSMCT24);
}

// nearly all of them: 8-bit indices, one block of 8 x 8, texel for pixel; false: nothing was done
bool CGSH_Gxm::ConvertBlock()
{
	typedef GsSwizzle::T8 T8;
	typedef GsSwizzle::C32 C32;
	auto frame = make_convertible<FRAME>(m_state.frame);
	auto tex0 = make_convertible<TEX0>(m_state.tex0);
	if(tex0.nPsm != PSMT8 || frame.nMask || frame.nPsm != PSMCT32 || !m_useUV || g_hostTrace) return false;
	uint32 a = static_cast<uint32>(m_vtx[0]->position), b = static_cast<uint32>(m_vtx[1]->position);
	uint32 ua = static_cast<uint32>(m_vtx[0]->uv) & 0x3FFF3FFF, ub = static_cast<uint32>(m_vtx[1]->uv) & 0x3FFF3FFF;
	if(b - a != 0x00800080 || ub - ua != 0x00800080) return false; // 12.4 and 10.4
	auto offset = make_convertible<XYOFFSET>(m_nReg[GS_REG_XYOFFSET_1 + make_convertible<PRMODE>(m_state.prim).nContext]);
	int32 x = static_cast<int32>(a & 0xFFFF) - static_cast<int32>(offset.nOffsetX), y = static_cast<int32>(a >> 16) - static_cast<int32>(offset.nOffsetY);
	if((x | y) < 0 || ((x | y) & 0x7F) || ((ua | ua >> 16) & 0x70)) return false;
	x >>= 4, y >>= 4;
	auto scissor = make_convertible<SCISSOR>(m_state.scissor);
	if(x < static_cast<int32>(scissor.scax0) || y < static_cast<int32>(scissor.scay0) || x + 7 > static_cast<int32>(scissor.scax1) || y + 7 > static_cast<int32>(scissor.scay1)) return false;

	uint64 clutKey = static_cast<uint64>(m_clutSerial) << 32 | tex0.nPsm << 16 | tex0.nCPSM << 8 | tex0.nCSA;
	if(clutKey != m_convertClutKey)
	{
		m_convertColors = GetColors(tex0);
		m_convertClutKey = clutKey;
	}
	uint32 u = (ua & 0xFFFF) >> 4 & (tex0.GetWidth() - 1), v = ua >> 20 & (tex0.GetHeight() - 1);
	uint32 from = GsSwizzle::BlockAddress<T8>(tex0.GetBufPtr(), tex0.nBufWidth, u, v);
	uint32 to = GsSwizzle::BlockAddress<C32>(frame.GetBasePtr(), frame.nWidth, x, y);
	const uint64 replacedKey = (m_state.tex0 & 0x3FFFFFFFFull) ^ clutKey << 8;
	if(replacedKey != m_replacedKey) m_replacedKey = replacedKey, m_replacedCount = 0;
	if(g_hostConversions && ConvertLater(from, to, (u >> 3 & 1) | (v >> 2 & 2)))
	{
		m_stats.conversions++, m_stats.conversionsKept++;
		Converted(to, to + 256);
		return true;
	}
	const uint8* src = m_pRAM + from;
	alignas(16) uint8 block[256];
	if(auto replaced = FindReplaced(from / 256))
	{
		src = replaced->raw;
		if(replaced->content) ContentBlock(*replaced->content, replaced->place, block), src = block;
	}
	else
		TouchBlock(from / 256, READ);
	const uint32 first = tex0.GetBufPtr() / 256, blocks = std::max<uint32>(32, tex0.nBufWidth * 64 * tex0.GetHeight() / 256);
	if(to / 256 - first < blocks && m_replacedCount < MOST_REPLACED && !FindReplaced(to / 256))
	{
		TouchBlock(to / 256, READ);
		auto& replaced = AddReplaced(to / 256);
		replaced.content = nullptr;
		memcpy(replaced.raw, m_pRAM + to, 256);
	}
	TouchBlock(to / 256, REPLACE);
	ConvertTexels(src, (u >> 3 & 1) | (v >> 2 & 2), m_convertColors->entries.data(), m_pRAM + to);
	m_stats.conversions++;
	Converted(to, to + 256);
	return true;
}

// The sprites that unpack a texture come sixteen at a time, thousands for each picture: each one gives a block another
// record, nothing else. Same result as ConvertBlock for each of them. The first write that is not of such a sprite.
const CGSH_Gxm::RegisterWrite* CGSH_Gxm::ConvertRun(const RegisterWrite* write, const RegisterWrite* end)
{
	const uint32 kick = write + 1 < end ? write[1].first : 0; // the game's: with a fog, that does not count here
	if(kick != GS_REG_XYZF2 && kick != GS_REG_XYZ2) return write;
	auto isSprite = [&](const RegisterWrite* w) { return end - w >= 4 && w[0].first == GS_REG_UV && w[1].first == kick && w[2].first == GS_REG_UV && w[3].first == kick; };
	if(!isSprite(write) || !m_drawEnabled || !m_ready) return write;
	if(m_stateDirty || !m_state.valid) UpdateState();
	if(!m_converting || !g_hostConversions || !m_useUV || g_hostTrace) return write;
	const auto frame = make_convertible<FRAME>(m_state.frame);
	const auto tex0 = make_convertible<TEX0>(m_state.tex0);
	if(tex0.nPsm != PSMT8 || frame.nMask || frame.nPsm != PSMCT32) return write;
	const auto offset = make_convertible<XYOFFSET>(m_nReg[GS_REG_XYOFFSET_1 + make_convertible<PRMODE>(m_state.prim).nContext]);
	const auto scissor = make_convertible<SCISSOR>(m_state.scissor);
	const int32 offsetX = offset.nOffsetX, offsetY = offset.nOffsetY, x0 = scissor.scax0, y0 = scissor.scay0, x1 = scissor.scax1, y1 = scissor.scay1;
	const uint64 clutKey = static_cast<uint64>(m_clutSerial) << 32 | tex0.nPsm << 16 | tex0.nCPSM << 8 | tex0.nCSA;
	const uint32 maskU = tex0.GetWidth() - 1, maskV = tex0.GetHeight() - 1;
	const uint32 fromPtr = tex0.GetBufPtr(), fromWidth = tex0.nBufWidth, toPtr = frame.GetBasePtr(), toWidth = frame.nWidth;
	const auto start = write;
	uint32 pageLo = 1, pageHi = 0; // written in one page of memory, not declared yet
	typedef GsSwizzle::T8::Storage S8;
	typedef GsSwizzle::C32::Storage S32;
	constexpr uint32 PAGE = CGsPixelFormats::PAGESIZE / 256;
	const uint32 fromBlock = fromPtr / 256, toBlock = toPtr / 256;
	const uint64 replacedKey = (m_state.tex0 & 0x3FFFFFFFFull) ^ clutKey << 8;
	uint32 source = 0, loser = 0, lost = 0; // the last record a texel block was taken from; those that lose the blocks written
	auto give = [&]() { if(lost) LoseBlocks(loser, lost), lost = 0; loser = 0; };
	for(; isSprite(write); write += 4)
	{
		__builtin_prefetch(write + 8), __builtin_prefetch(write + 10);
		const uint32 a = static_cast<uint32>(write[1].second), b = static_cast<uint32>(write[3].second);
		const uint32 ua = static_cast<uint32>(write[0].second) & 0x3FFF3FFF, ub = static_cast<uint32>(write[2].second) & 0x3FFF3FFF;
		if(b - a != 0x00800080 || ub - ua != 0x00800080) break;
		int32 x = static_cast<int32>(a & 0xFFFF) - offsetX, y = static_cast<int32>(a >> 16) - offsetY;
		if((x | y) < 0 || ((x | y) & 0x7F) || ((ua | ua >> 16) & 0x70)) break;
		x >>= 4, y >>= 4;
		if(x < x0 || y < y0 || x + 7 > x1 || y + 7 > y1) break;
		if(clutKey != m_convertClutKey)
		{
			m_convertColors = GetColors(tex0);
			m_convertClutKey = clutKey;
		}
		if(replacedKey != m_replacedKey) m_replacedKey = replacedKey, m_replacedCount = 0;
		const uint32 u = (ua & 0xFFFF) >> 4 & maskU, v = ua >> 20 & maskV, ux = x, uy = y;
		const uint32 from = (fromBlock + (u / 128 + v / 64 * (fromWidth * 64) / 128) * PAGE + S8::m_nBlockSwizzleTable[v / 16 % 4][u / 16 % 8]) % BLOCKS;
		const uint32 to = (toBlock + (ux / 64 + uy / 32 * toWidth) * PAGE + S32::m_nBlockSwizzleTable[uy / 8 % 4][ux / 8 % 8]) % BLOCKS;
		const uint32 quarter = (u >> 3 & 1) | (v >> 2 & 2);
		// as ConvertLater, for the usual case: the texels are of the same upload as those before, and the block written is of
		// an upload or of a conversion that covers whole blocks
		const uint32 owner = m_owner[from], old = m_owner[to];
		if(owner && owner == source && m_replacedAt[from] >= m_replacedCount && m_replacedAt[to] >= m_replacedCount && old != source && (!old || m_records[old].whole))
		{
			if(old)
			{
				if(old != loser) give(), loser = old;
				lost++;
			}
			m_records[m_convertRecord].blocks++, m_records[m_convertRecord].owned++;
			m_unstoredCount += 1 - m_unstored[to];
			m_owner[to] = m_convertRecord;
			m_place[to] = m_place[from] * 4 + quarter;
			m_unstored[to] = 1;
			m_versions[to]++;
		}
		else
		{
			give();
			source = 0;
			if(!ConvertLater(from * 256, to * 256, quarter)) break;
			// what the case above needs: the record of the texels is still there, and that of the conversions is of its content
			const auto& r = m_records[owner];
			if(owner && !r.colors && r.whole && r.content && r.content == m_records[m_convertRecord].content && r.content->psm != PSMCT24) source = owner;
		}
		const uint32 lo = to * 256;
		if(lo / CGsPixelFormats::PAGESIZE != pageLo / CGsPixelFormats::PAGESIZE || pageLo > pageHi)
		{
			if(pageLo < pageHi) Converted(pageLo, pageHi);
			pageLo = lo, pageHi = lo + 256;
		}
		else
			pageLo = std::min(pageLo, lo), pageHi = std::max(pageHi, lo + 256);
	}
	give();
	if(pageLo < pageHi) Converted(pageLo, pageHi);
	if(write != start)
	{
		m_nReg[GS_REG_UV] = write[-2].second, m_nReg[kick] = write[-1].second;
		m_stats.conversions += (write - start) / 4, m_stats.conversionsKept += (write - start) / 4;
	}
	return write;
}

void CGSH_Gxm::ConvertSprite()
{
	if(ConvertBlock()) return;
	auto frame = make_convertible<FRAME>(m_state.frame);
	auto prim = make_convertible<PRMODE>(m_state.prim);
	auto tex0 = make_convertible<TEX0>(m_state.tex0);
	auto scissor = make_convertible<SCISSOR>(m_state.scissor);
	XYZ a, b;
	a <<= m_vtx[0]->position;
	b <<= m_vtx[1]->position;
	float x0 = a.GetX() - m_offsetX, y0 = a.GetY() - m_offsetY, x1 = b.GetX() - m_offsetX, y1 = b.GetY() - m_offsetY;
	float u0, v0, u1, v1;
	if(prim.nUseUV)
	{
		UV ua, ub;
		ua <<= m_vtx[0]->uv;
		ub <<= m_vtx[1]->uv;
		u0 = ua.GetU(), v0 = ua.GetV(), u1 = ub.GetU(), v1 = ub.GetV();
	}
	else
	{
		float s[2], t[2], qa, qb;
		memcpy(s, &m_vtx[0]->st, 8);
		memcpy(t, &m_vtx[1]->st, 8);
		uint32 q = m_vtx[0]->rgbaq >> 32;
		memcpy(&qa, &q, 4);
		q = m_vtx[1]->rgbaq >> 32;
		memcpy(&qb, &q, 4);
		if(qa == 0) qa = 1;
		if(qb == 0) qb = 1;
		u0 = s[0] / qa * tex0.GetWidth(), v0 = s[1] / qa * tex0.GetHeight();
		u1 = t[0] / qb * tex0.GetWidth(), v1 = t[1] / qb * tex0.GetHeight();
	}
	if(x1 < x0) std::swap(x0, x1), std::swap(u0, u1);
	if(y1 < y0) std::swap(y0, y1), std::swap(v0, v1);
	if(x1 <= x0 || y1 <= y0) return;
	// GS rule: pixels whose integer coordinates are in [x0, x1)
	int px0 = std::max<int>(std::ceil(x0), scissor.scax0), px1 = std::min<int>(std::ceil(x1), scissor.scax1 + 1);
	int py0 = std::max<int>(std::ceil(y0), scissor.scay0), py1 = std::min<int>(std::ceil(y1), scissor.scay1 + 1);
	float du = (u1 - u0) / (x1 - x0), dv = (v1 - v0) / (y1 - y0);
	uint32 wmask = tex0.GetWidth() - 1, hmask = tex0.GetHeight() - 1;
	if(g_hostTrace)
	{
		auto bits = [](float f) { uint32 v; memcpy(&v, &f, 4); return static_cast<unsigned>(v); };
		extern uint8* g_hostEeRam;
		void HostTraceDump(const char*, const void*, unsigned);
		if(static bool once = false; tex0.GetBufPtr() == 0x376E00 && !once) once = true, HostTraceDump("ee", g_hostEeRam, 0x2000000);
		HostLog("[TRACE] convert to %06X %d,%d-%d,%d uv %08X %08X d %08X %08X mask %08X psm %02X from %06X", static_cast<unsigned>(frame.GetBasePtr()), px0, py0, px1, py1, bits(u0), bits(v0), bits(du), bits(dv), static_cast<unsigned>(frame.nMask), static_cast<unsigned>(tex0.nPsm), static_cast<unsigned>(tex0.GetBufPtr()));
	}

	uint64 clutKey = static_cast<uint64>(m_clutSerial) << 32 | tex0.nPsm << 16 | tex0.nCPSM << 8 | tex0.nCSA;
	if(clutKey != m_convertClutKey)
	{
		m_convertColors = GetColors(tex0);
		m_convertClutKey = clutKey;
	}
	auto& clut = m_convertColors->entries;
	uint32 keep = frame.nMask | (frame.nPsm == PSMCT24 ? 0xFF000000 : 0);
	CGsPixelFormats::CPixelIndexorPSMCT32 dst(m_pRAM, frame.GetBasePtr(), frame.nWidth);
	m_stats.conversions++;
	if(px0 < 0 || py0 < 0 || px1 <= px0 || py1 <= py0) return;
	auto whole = [](float f) { int i = static_cast<int>(f); return i - (f < i); }; // floor
	// nearly all of them: 8-bit indices, one block of 8 x 8, texel for pixel
	if(tex0.nPsm == PSMT8 && !keep && du == 1 && dv == 1 && px1 - px0 == 8 && py1 - py0 == 8 && !(px0 & 7) && !(py0 & 7))
	{
		typedef GsSwizzle::T8 T8;
		uint32 u = whole(u0 + (px0 - x0)), v = whole(v0 + (py0 - y0));
		if((u & 7) == 0 && (v & 7) == 0)
		{
			alignas(16) uint32 texels[64];
			u &= wmask, v &= hmask;
			const uint8* page = m_pRAM + (GsSwizzle::Page<T8>(tex0.GetBufPtr(), tex0.nBufWidth, u, v) & GsSwizzle::MASK);
			if(page + CGsPixelFormats::PAGESIZE <= m_pRAM + RAMSIZE)
			{
				TouchBlock(GsSwizzle::BlockAddress<T8>(tex0.GetBufPtr(), tex0.nBufWidth, u, v) / 256, READ);
				TouchBlock(GsSwizzle::BlockAddress<GsSwizzle::C32>(frame.GetBasePtr(), frame.nWidth, px0, py0) / 256, REPLACE);
				for(uint32 y = 0; y < 8; y++)
				{
					const uint32* row = GsSwizzle::Row<T8>(v + y) + u % T8::Storage::PAGEWIDTH;
					for(uint32 x = 0; x < 8; x++) texels[y * 8 + x] = clut[page[row[x]]];
				}
				uint32 at = GsSwizzle::BlockAddress<GsSwizzle::C32>(frame.GetBasePtr(), frame.nWidth, px0, py0);
				GsSwizzle::C32::Write(m_pRAM + at, reinterpret_cast<uint8*>(texels), 32, vdupq_n_u32(0));
				Converted(at, at + 256);
				return;
			}
		}
	}
	// the rest of them (street furniture, people): the same with 4-bit indices, up to 500 for a picture
	if(tex0.nPsm == PSMT4 && !keep && du == 1 && dv == 1 && px1 - px0 == 8 && py1 - py0 == 8 && !(px0 & 7) && !(py0 & 7))
	{
		typedef GsSwizzle::T4 T4;
		const uint32 u = whole(u0 + (px0 - x0)) & wmask, v = whole(v0 + (py0 - y0)) & hmask;
		if((u & 7) == 0 && (v & 7) == 0)
		{
			const uint32 from = GsSwizzle::BlockAddress<T4>(tex0.GetBufPtr(), tex0.nBufWidth, u, v), to = GsSwizzle::BlockAddress<GsSwizzle::C32>(frame.GetBasePtr(), frame.nWidth, px0, py0);
			alignas(16) uint8 indices[T4::BW * T4::BH];
			alignas(16) uint32 texels[64];
			TouchBlock(from / 256, READ);
			TouchBlock(to / 256, REPLACE);
			T4::Read(m_pRAM + from, indices, T4::BW);
			const uint8* row = indices + v % T4::BH * T4::BW + u % T4::BW;
			for(uint32 y = 0; y < 8; y++, row += T4::BW)
				for(uint32 x = 0; x < 8; x++) texels[y * 8 + x] = clut[row[x]];
			GsSwizzle::C32::Write(m_pRAM + to, reinterpret_cast<uint8*>(texels), 32, vdupq_n_u32(0));
			Converted(to, to + 256);
			return;
		}
	}
	TouchPixels(tex0.nPsm, tex0.GetBufPtr(), tex0.nBufWidth, 0, 0, tex0.GetWidth(), tex0.GetHeight(), false);
	TouchPixels(keep ? PSMCT24 : PSMCT32, frame.GetBasePtr(), frame.nWidth, px0, py0, px1 - px0, py1 - py0, true);
	uint32 lo = RAMSIZE, hi = 0;
	auto run = [&](auto& src, auto index) {
		for(int y = py0; y < py1; y++)
		{
			uint32 v = whole(v0 + (y - y0) * dv) & hmask;
			for(int x = px0; x < px1; x++)
			{
				uint32 u = whole(u0 + (x - x0) * du) & wmask;
				uint32* out = dst.GetPixelAddress(x, y);
				*out = (*out & keep) | (clut[index(src.GetPixel(u, v))] & ~keep);
				uint32 at = reinterpret_cast<uint8*>(out) - m_pRAM;
				lo = std::min(lo, at);
				hi = std::max(hi, at + 4);
			}
		}
	};
	if(tex0.nPsm == PSMT8)
	{
		CGsPixelFormats::CPixelIndexorPSMT8 src(m_pRAM, tex0.GetBufPtr(), tex0.nBufWidth);
		run(src, [](uint32 c) { return c & 255; });
	}
	else if(tex0.nPsm == PSMT4)
	{
		CGsPixelFormats::CPixelIndexorPSMT4 src(m_pRAM, tex0.GetBufPtr(), tex0.nBufWidth);
		run(src, [](uint32 c) { return c & 15; });
	}
	else
	{
		CGsPixelFormats::CPixelIndexorPSMCT32 src(m_pRAM, tex0.GetBufPtr(), tex0.nBufWidth);
		uint32 shift = tex0.nPsm == PSMT4HH ? 28 : 24, mask = tex0.nPsm == PSMT8H ? 255 : 15;
		run(src, [=](uint32 c) { return c >> shift & mask; });
	}
	if(hi > lo) Converted(lo, hi);
}

// what a conversion wrote; those of one page of memory count as one
void CGSH_Gxm::Converted(uint32 lo, uint32 hi)
{
	const uint32 page = CGsPixelFormats::PAGESIZE;
	if(lo / page == (hi - 1) / page)
		for(auto& c : m_converted)
			if(c.first / page == lo / page && (c.second - 1) / page == lo / page)
			{
				c.first = std::min(c.first, lo), c.second = std::max(c.second, hi);
				return;
			}
	m_converted.emplace_back(lo, hi);
}

void CGSH_Gxm::ApplyConversions()
{
	for(auto& c : m_converted)
	{
		m_textures.InvalidateRange(c.first, c.second - c.first);
		InvalidateTargets(c.first, c.second - c.first);
	}
	m_converted.clear();
}

//--------------------------------------------------------------- transfers

static uint32 g_traceData = 0x811C9DC5, g_traceBytes = 0;

void CGSH_Gxm::TransferWrite(const uint8* data, uint32 length)
{
	HOST_ZONE zone(HOST_GS, GS_UPLOAD);
	m_replacedCount = 0;
	if(g_hostTrace)
	{
		for(uint32 i = 0; i < length; i++) g_traceData = (g_traceData ^ data[i]) * 0x01000193;
		g_traceBytes += length;
	}
	auto blt = make_convertible<BITBLTBUF>(m_nReg[GS_REG_BITBLTBUF]);
	auto pos = make_convertible<TRXPOS>(m_nReg[GS_REG_TRXPOS]);
	auto reg = make_convertible<TRXREG>(m_nReg[GS_REG_TRXREG]);
	uint32 x = pos.nDSAX, y = pos.nDSAY, w = reg.nRRW;
	m_film.now = false;
	if(m_trxCtx.nRRX == 0 && m_trxCtx.nRRY == 0)
	{
		if(length == m_trxCtx.nRealSize && TransferContent(blt, x, y, w, reg.nRRH, data, length)) return;
	}
	TouchPixels(blt.nDstPsm, blt.GetDstPtr(), blt.nDstWidth, x, y, w, reg.nRRH, true, g_hostPalettes && length == m_trxCtx.nRealSize && IsPalette(blt.nDstPsm, x, y, w, reg.nRRH)); // for each piece: see m_versions
	if(m_film.now && !((x | y) & 7) && blt.nDstWidth)
	{
		// the data of the next command follows (CGsCommandQueue::PostData): asked for ahead, nothing more
		m_trxCtx.nDirty |= GsSwizzle::UploadSquare(m_pRAM, blt.GetDstPtr(), blt.nDstWidth, x, y, data, m_film.nextX, m_film.nextY, data + ((length + 0x10 + 63) & ~63u));
		return;
	}
	if(w && x + w <= 2048)
	{
		auto upload = [&](auto format, uint32 count) {
			typedef decltype(format) F;
			m_trxCtx.nDirty |= GsSwizzle::Upload<F>(m_pRAM, blt.GetDstPtr(), blt.nDstWidth, x, y, w, m_trxCtx.nRRX, m_trxCtx.nRRY, data, count);
		};
		switch(blt.nDstPsm)
		{
		case PSMT8: return upload(GsSwizzle::T8(), length);
		case PSMT4: return upload(GsSwizzle::T4(), length * 2);
		case PSMCT32: return upload(GsSwizzle::C32(), length / 4);
		case PSMCT24:
			if(!blt.nDstWidth) break;
			m_trxCtx.nDirty |= TransferWrite24(blt, x, y, w, data, length);
			return;
		}
	}
	CGSHandler::TransferWrite(data, length);
}

// Palettes, about sixty for each picture: rows of pixels, the high byte stays
bool CGSH_Gxm::TransferWrite24(const BITBLTBUF& blt, uint32 x, uint32 y, uint32 w, const uint8* data, uint32 length)
{
	typedef GsSwizzle::C32 C32;
	uint32 changed = 0;
	for(uint32 count = (length + 2) / 3; count;)
	{
		const uint32 atX = x + m_trxCtx.nRRX, atY = (y + m_trxCtx.nRRY) % 2048, n = std::min<uint32>(count, w - m_trxCtx.nRRX);
		const uint32* row = GsSwizzle::Row<C32>(atY);
		for(uint32 i = 0; i < n; i++, data += 3)
		{
			const uint32 page = GsSwizzle::Page<C32>(blt.GetDstPtr(), blt.nDstWidth, atX + i, atY);
			auto to = reinterpret_cast<uint32*>(m_pRAM + ((page + row[(atX + i) % C32::Storage::PAGEWIDTH]) & GsSwizzle::MASK));
			const uint32 now = (*to & 0xFF000000) | data[0] | data[1] << 8 | data[2] << 16;
			changed |= *to ^ now;
			*to = now;
		}
		count -= n;
		m_trxCtx.nRRX += n;
		if(m_trxCtx.nRRX == w) m_trxCtx.nRRX = 0, m_trxCtx.nRRY++;
	}
	return changed != 0;
}

void CGSH_Gxm::ProcessHostToLocalTransfer()
{
	if(g_hostTrace)
	{
		auto blt = make_convertible<BITBLTBUF>(m_nReg[GS_REG_BITBLTBUF]);
		auto reg = make_convertible<TRXREG>(m_nReg[GS_REG_TRXREG]);
		HostLog("[TRACE] transfer to %06X bw %d psm %02X %dx%d %u bytes %08X", static_cast<unsigned>(blt.GetDstPtr()), static_cast<int>(blt.nDstWidth), static_cast<unsigned>(blt.nDstPsm), static_cast<int>(reg.nRRW), static_cast<int>(reg.nRRH), static_cast<unsigned>(g_traceBytes), static_cast<unsigned>(g_traceData));
		auto pos = make_convertible<TRXPOS>(m_nReg[GS_REG_TRXPOS]);
		uint32 h = 0x811C9DC5, from = blt.GetDstPtr(), to = std::min<uint32>(from + ((g_traceBytes + 255) & ~255), RAMSIZE);
		for(uint32 i = from; i < to; i++) h = (h ^ m_pRAM[i]) * 0x01000193;
		HostLog("[TRACE] written %06X at %d,%d dirty %d: %08X", static_cast<unsigned>(from), static_cast<int>(pos.nDSAX), static_cast<int>(pos.nDSAY), static_cast<int>(m_trxCtx.nDirty), static_cast<unsigned>(h));
		g_traceData = 0x811C9DC5, g_traceBytes = 0;
	}
	auto bltBuf = make_convertible<BITBLTBUF>(m_nReg[GS_REG_BITBLTBUF]);
	auto trxReg = make_convertible<TRXREG>(m_nReg[GS_REG_TRXREG]);
	auto trxPos = make_convertible<TRXPOS>(m_nReg[GS_REG_TRXPOS]);
	auto [address, size] = GsTransfer::GetDstRange(bltBuf, trxReg, trxPos);
	// same bytes as GS memory already had: still news for a target that the GPU has drawn over (black
	// rectangles in the logo videos otherwise)
	if(!m_trxCtx.nDirty && !IsDrawn(address, size)) return;
	Flush();
	m_state.valid = false;
	if(m_trxCtx.nDirty) m_textures.InvalidateRange(address, size);
	InvalidateTargets(address, size);
}

void HostTraceDump(const char* name, const void* data, unsigned size);

void CGSH_Gxm::WriteBackMemoryCache()
{
	if(g_hostTrace) HostTraceDump("gs-load", m_pRAM, RAMSIZE);
	Flush();
	m_state.valid = false;
	m_clutSerial++;
	ForgetPalettes();
	ForgetUploads();
	m_textures.InvalidateRange(0, RAMSIZE);
	InvalidateTargets(0, RAMSIZE);
}

void CGSH_Gxm::SyncMemoryCache()
{
	TouchRange(0, RAMSIZE, READ);
	ApplyLoads();
}

void CGSH_Gxm::ProcessLocalToHostTransfer()
{
	// the game reads nothing back (NOTES.md, step 2)
}

void CGSH_Gxm::ProcessLocalToLocalTransfer()
{
	static bool said = false;
	if(!said) HostLog("[GS] local to local transfer: not handled");
	said = true;
}

void CGSH_Gxm::ProcessClutTransfer(uint32, uint32)
{
	m_clutSerial++;
	Flush();
	m_state.valid = false;
}

//--------------------------------------------------------------- screen

// The longest time between two images, and what the game did meanwhile when it was long
volatile uint32 g_hostShownUs = 0;
volatile uint32 g_hostLongestGap = 0;
static uint32 s_shownBeat = 0;
volatile uint32 g_hostShownTimes[HOST_SHOWN], g_hostShownCount = 0; // of each image, for images.cpp

void HostGap(const char* what, uint32 now, uint32 end)
{
	uint32 first = std::max<int64>(s_shownBeat, static_cast<int64>(end) - HOST_BEATS + 64), n = end - first;
	if(!n) return;
	const auto& a = g_hostBeats[first % HOST_BEATS];
	const auto& b = g_hostBeats[(end - 1) % HOST_BEATS];
	std::string line;
	for(uint32 i = 0, step = std::max<uint32>(1, n / 24); i < n; i += step)
	{
		const auto& beat = g_hostBeats[(first + i) % HOST_BEATS];
		char text[48];
		snprintf(text, sizeof(text), " %u:%06X/%u/%u", (beat.us - g_hostShownUs) / 1000, beat.pc, beat.lists - a.lists, beat.asked - a.asked);
		line += text;
	}
	// where the hero is, and the state of the city around (as maccheck's "city")
	auto u = [](uint32 at) { return *reinterpret_cast<uint32*>(g_hostEeRam + (at & 0x1FFFFFC)); };
	auto f = [](uint32 at) { return *reinterpret_cast<float*>(g_hostEeRam + (at & 0x1FFFFFC)); };
	if(!g_hostEeRam) return;
	uint32 hero = u(u(u(0x5E2A90) + 456) + 48), part = u(u(u(0x5E3B70)) + 32);
	HostLog("[%s] %u ms without a new image: %u vertical blanks, %u lists, %u KB asked from the disc | hero %.0f %.0f %.0f, city state %u | ms:pc/lists/KB%s",
	        what, (now - g_hostShownUs) / 1000, end - s_shownBeat, b.lists - a.lists, b.asked - a.asked, f(hero + 48), f(hero + 52), f(hero + 56), u(part + 28), line.c_str());
}

static void PictureShown()
{
	uint32 now = static_cast<uint32>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
	uint32 end = g_hostBeatCount;
	static const uint32 LONG_VBLANKS = 25; // half a second
	if(g_hostShownUs)
	{
		if(now - g_hostShownUs > g_hostLongestGap) g_hostLongestGap = now - g_hostShownUs;
		if(end - s_shownBeat >= LONG_VBLANKS) HostGap("GAP", now, end);
	}
	g_hostShownUs = now;
	g_hostShownTimes[g_hostShownCount % HOST_SHOWN] = now;
	__sync_synchronize();
	g_hostShownCount = g_hostShownCount + 1;
	s_shownBeat = end;
}

int g_hostShowFor = 0; // the image being given to the screen: how many of its refreshes the game made it for (HostPace.h)
// The settings page: two pictures that the EE's thread draws in turn
void CGSH_Gxm::InitMenu()
{
	m_menuFs = LoadShader("menu_fs", MENU_FS, true);
	if(!m_menuFs.program) return;
	SceGxmBlendInfo blend = {};
	blend.colorMask = SCE_GXM_COLOR_MASK_ALL;
	blend.colorFunc = blend.alphaFunc = SCE_GXM_BLEND_FUNC_ADD;
	blend.colorSrc = SCE_GXM_BLEND_FACTOR_SRC_ALPHA, blend.colorDst = SCE_GXM_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
	blend.alphaSrc = SCE_GXM_BLEND_FACTOR_ZERO, blend.alphaDst = SCE_GXM_BLEND_FACTOR_ONE;
	int r = sceGxmShaderPatcherCreateFragmentProgram(patcher, m_menuFs.id, SCE_GXM_OUTPUT_REGISTER_FORMAT_UCHAR4, SCE_GXM_MULTISAMPLE_NONE, &blend, m_presentVs.program, &m_menuFragmentProgram);
	uint32_t* pictures[Menu::PICTURES];
	for(int i = 0; i < Menu::PICTURES && r >= 0; i++)
	{
		pictures[i] = static_cast<uint32_t*>(vram.Alloc(Menu::WIDTH * Menu::HEIGHT * 4, 256));
		if(!pictures[i]) r = -1;
		else r = sceGxmTextureInitLinear(&m_menuTextures[i], pictures[i], SCE_GXM_TEXTURE_FORMAT_U8U8U8U8_ABGR, Menu::WIDTH, Menu::HEIGHT, 0);
	}
	if(r < 0) HostLog("[GS] no settings page: %08X", r);
	else Menu::SetPictures(pictures);
}

void CGSH_Gxm::DrawMenu() // in the scene of Present
{
	int rows, picture = Menu::Shown(rows);
	if(picture < 0) return;
	auto& data = m_frames[m_frameNumber % FRAMES];
	const float x0 = (SCREEN_W - Menu::WIDTH) / 2, y0 = rows == Menu::HEIGHT ? (SCREEN_H - rows) / 2 : 442;
	const uint32 vertices = m_vertexPos + 3 * sizeof(VTX), first = m_indexPos + 4 * sizeof(uint16); // after the image's
	for(int i = 0; i < 4; i++)
	{
		const float u = i & 1, v = i >> 1;
		VTX corner = {(x0 + u * Menu::WIDTH) / SCREEN_W * 2 - 1, 1 - (y0 + v * rows) / SCREEN_H * 2, 0, 0, u, v * rows / Menu::HEIGHT, 1, 0};
		memcpy(data.vertices + vertices + i * sizeof(VTX), &corner, sizeof(corner));
	}
	auto indices = reinterpret_cast<uint16*>(reinterpret_cast<uint8*>(data.indices) + first);
	const uint16 two[6] = {0, 1, 2, 2, 1, 3};
	memcpy(indices, two, sizeof(two));
	sceGxmSetFragmentProgram(context, m_menuFragmentProgram);
	sceGxmSetVertexStream(context, 0, data.vertices + vertices);
	sceGxmSetFragmentTexture(context, 0, &m_menuTextures[picture]);
	sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, indices, 6);
}

// Between two images: the targets keep their memory, the depth buffers are made again (the game clears its own at each image)
void CGSH_Gxm::ChangeSmooth(int wanted)
{
	EndScene();
	g_hostSmooth = wanted;
	for(auto& t : m_targets)
		if(t->width >= 512) sceGxmColorSurfaceSetScaleMode(&t->surface, Smooth(t->width) == SCE_GXM_MULTISAMPLE_NONE ? SCE_GXM_COLOR_SURFACE_SCALE_NONE : SCE_GXM_COLOR_SURFACE_SCALE_MSAA_DOWNSCALE);
	m_depths.erase(std::remove_if(m_depths.begin(), m_depths.end(), [&](auto& d) {
		               if(d->width < 512) return false;
		               m_garbage.emplace_back(d->mem, m_frameNumber);
		               return true;
	               }),
	               m_depths.end());
	for(auto& last : m_lastDraws) last.valid = false; // they know their programs, made for the other mode
	m_last = nullptr;
	HostLog("[GS] smooth edges: %d", g_hostSmooth);
}

void CGSH_Gxm::Present(const TargetPtr& target, float u1, float v1)
{
	PictureShown();
#ifdef __vita__
	if(g_bench.on) BenchPace(PACE_GIVEN, 0);
#endif
	HOST_ZONE zone(HOST_GS, GS_PRESENT);
	EndScene();
	auto& data = m_frames[m_frameNumber % FRAMES];
	if(m_vertexPos + 7 * sizeof(VTX) > VERTEX_BYTES || m_indexPos + 24 > INDEX_BYTES) RingFull();
	auto rt = GetRenderTarget(SCREEN_W, SCREEN_H);
	if(!rt) return;
	int r = sceGxmBeginScene(context, 0, rt, nullptr, nullptr, m_screenSync[m_back], &m_screenSurface[m_back], &m_noDepth);
	if(r < 0)
	{
		HostLog("[GS] present: %08X", r);
		return;
	}
	const float corner[3][2] = {{0, 0}, {2, 0}, {0, 2}}; // one triangle over the screen
	for(int i = 0; i < 3; i++)
	{
		VTX v = {corner[i][0] * 2 - 1, 1 - corner[i][1] * 2, 0, 0, corner[i][0] * u1, corner[i][1] * v1, 1, 0};
		memcpy(data.vertices + m_vertexPos + i * sizeof(VTX), &v, sizeof(v));
	}
	auto idx = reinterpret_cast<uint16*>(reinterpret_cast<uint8*>(data.indices) + m_indexPos);
	for(int i = 0; i < 3; i++) idx[i] = i;
	SceGxmTexture texture = target->texture;
	sceGxmTextureSetMagFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
	sceGxmTextureSetMinFilter(&texture, SCE_GXM_TEXTURE_FILTER_LINEAR);
	sceGxmTextureSetUAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP);
	sceGxmTextureSetVAddrMode(&texture, SCE_GXM_TEXTURE_ADDR_CLAMP);
	sceGxmSetDefaultRegionClipAndViewport(context, SCREEN_W - 1, SCREEN_H - 1);
	sceGxmSetCullMode(context, SCE_GXM_CULL_NONE);
	sceGxmSetFrontDepthFunc(context, SCE_GXM_DEPTH_FUNC_ALWAYS);
	sceGxmSetFrontDepthWriteEnable(context, SCE_GXM_DEPTH_WRITE_DISABLED);
	sceGxmSetVertexProgram(context, m_presentVertexProgram);
	sceGxmSetFragmentProgram(context, m_presentFragmentProgram);
	sceGxmSetVertexStream(context, 0, data.vertices + m_vertexPos);
	sceGxmSetFragmentTexture(context, 0, &texture);
	sceGxmDraw(context, SCE_GXM_PRIMITIVE_TRIANGLES, SCE_GXM_INDEX_FORMAT_U16, idx, 3);
	DrawMenu();
	SceGxmNotification done = {m_fenceAddress, m_frameNumber};
	g_hostImages = m_frameNumber;
	sceGxmEndScene(context, nullptr, &done);
	sceGxmPadHeartbeat(&m_screenSurface[m_back], m_screenSync[m_back]);
	const SHOWN shown = {m_screen[m_back], g_hostShowFor};
	g_hostShowFor = 0;
	sceGxmDisplayQueueAddEntry(m_screenSync[m_front], m_screenSync[m_back], &shown);
	m_front = m_back;
	m_back = (m_back + 1) % SCREEN_BUFFERS;
	m_stats.presents++;
	NextFrame();
	m_batchVertex = m_batchIndex = 0;
}

void CGSH_Gxm::FlipImpl(const DISPLAY_INFO& info)
{
	if(static int flips = 0; g_hostTrace && flips < 3)
	{
		char name[16];
		snprintf(name, sizeof(name), "gs-flip%d", flips++);
		void HostTraceDump(const char*, const void*, unsigned);
		HostTraceDump(name, m_pRAM, RAMSIZE);
	}
	if(m_ready)
	{
		Flush();
		ApplyConversions();
		m_state.valid = false;
		auto layer = &info.layers[0];
		if(!layer->enabled) layer = &info.layers[1];
		// one image of the game lasts two vblanks: show it once
		uint64 key = static_cast<uint64>(layer->bufPtr) << 32 | layer->bufWidth << 16 | layer->height;
		// (an image may be complete when the one before is shown: nothing is drawn between the two)
		auto isNews = [&]() { auto target = FindTarget(layer->bufPtr, layer->bufWidth, layer->psm, false); return target && target->isNews; };
		if(layer->enabled && layer->bufWidth && key != m_presentKey && (m_drawnSincePresent || isNews()))
		{
			if(auto target = FindTarget(layer->bufPtr, layer->bufWidth, layer->psm, true))
			{
				RefreshTarget(target, layer->height);
				Present(target, std::min(1.0f, static_cast<float>(layer->width) / target->width),
				        std::min(1.0f, static_cast<float>(layer->height) / TARGET_HEIGHT));
				target->usedAt = ++m_uses;
				m_presentKey = key;
				target->isNews = false;
				m_drawnSincePresent = false;
				if(g_hostSmooth != g_hostSmoothWanted) ChangeSmooth(g_hostSmoothWanted);
				m_presentedAt = m_drawCallCount;
				m_flipsSame = 0;
			}
		}
		else if(++m_flipsHeld >= 2)
		{
			// single-buffered screens (loading, movies): refresh them too, if they changed; the game may
			// also be slow to draw its next image, elsewhere
			m_flipsHeld = 0;
			auto target = m_drawnSincePresent && layer->enabled && layer->bufWidth ? FindTarget(layer->bufPtr, layer->bufWidth, layer->psm, true) : nullptr;
			if(!target || target->drawnAt > m_presentedAt || target->cleared || target->area.HasDirtyPages() || ++m_flipsSame >= 12) m_presentKey = 0;
		}
	}
	CGSHandler::FlipImpl(info);
}
