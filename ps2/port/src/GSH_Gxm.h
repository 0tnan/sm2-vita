// GS -> GXM for the PS Vita. Draws are batched by GS state; a GXM scene stays
// open while the target does not change. The game's small palette conversions
// (textured sprites into a 2048-wide target laid over its texture area) are
// done by the CPU in GS memory: as GPU scenes they would cost ~0.5 ms each.
#pragma once
#include <arm_neon.h>
#include <atomic>
#include <array>
#include <memory>
#include <deque>
#include <unordered_map>
#include "key_map.h"
#include <vector>
#include "gs/GSHandler.h"
#include "gs/GsCachedArea.h"
#include "gs_textures.h"
#include "gxm_core.h"
#include "gs_shaders.h"

class CGSH_Gxm : public CGSHandler
{
public:
	CGSH_Gxm();
	static FactoryFunction GetFactoryFunction();

	void ProcessHostToLocalTransfer() override;
	void TransferWrite(const uint8*, uint32) override;
	void ProcessLocalToHostTransfer() override;
	void ProcessLocalToLocalTransfer() override;
	void ProcessClutTransfer(uint32, uint32) override;

	struct STATS
	{
		uint32 presents, draws, scenes, vertices, conversions, texUploads, texBytes, waits, waitsTarget, waitsRing, targetBytes, renames;
		uint32 uploads, uploadsSame, uploadsKnown, storedBytes; // whole textures sent by the game, of which same as what was there, seen before; written to GS memory
		uint32 conversionsKept, texturesKept; // left for later; textures made of those, seen before
		uint32 paletteLoads, paletteReads; // of the palette buffer; from GS memory
		uint32 uploadsLate; // sent without their data, but forgotten in between
		uint32 uploadsFilm; // squares of the pictures of a film, straight to GS memory
		uint32 records, contents, contentBytes; // now: places with a texture as it was sent, those textures
		uint32 meshVertices, meshes, meshDraws, people, meshesCopied; // the same for those whose program the GPU does
		uint32 palettesSent, palettesOut; // to the GPU; no room, the oldest ones go away
		uint32 listsReady, listsMade, listsNew, listAreas; // triangles that were there already; put there; never seen, or no room; areas taken back
		uint32 drawsSame; // with the registers of the one before, but for the texture
		uint32 stripVertices, stripsCopied, stripsFlat, stripsUv, stripsConverted, areasShort; // vertices read by the GPU where the geometry's threads put them; strips that had to be copied; no room for one
	};
	STATS FetchStats(); // since the last call
	const STATS& GetStats() const { return m_stats; } // the same, but they go on
	bool IsReady() const { return m_ready; }

protected:
	void InitializeImpl() override;
	void ReleaseImpl() override;
	void ResetImpl() override;
	void FlipImpl(const DISPLAY_INFO&) override;
	void WriteRegisterImpl(uint8, uint64) override;
	void SubmitWriteBufferImpl(const RegisterWrite*, const RegisterWrite*) override;
	uint64 HashImage(const void*, uint32) override;
	bool IsImageKnown(uint64) const override;
	GPU_VERTEX* TakeVertexArea() override;
	void GiveVertexArea(GPU_VERTEX*) override;
	void WriteBackMemoryCache() override; // a saved state was loaded: all of the GS memory changed
	void SyncMemoryCache() override;      // a state is about to be saved

private:
	enum
	{
		FRAMES = 3,           // frames the CPU may be ahead of the GPU, plus one
		VERTEX_BYTES = 4 * 1024 * 1024,
		INDEX_BYTES = 1024 * 1024,
		PALETTES_16 = 4096, PALETTES_256 = 1280, // that the GPU has
		TARGET_HEIGHT = 512,
	};

	struct VTX
	{
		float x, y, z;
		uint32 color;
		float s, t, q;
		uint32 fog;
	};
	static_assert(sizeof(VTX) == 32, "vertex layout is shared with the vertex program");

	// Shared by the GS thread with itself only: counted without the atomic operations of std::shared_ptr, about a millisecond per picture
#ifdef __vita__
	template <typename T>
	using Local = std::__shared_ptr<T, __gnu_cxx::_S_single>;
	template <typename T>
	static Local<T> MakeLocal() { return std::__make_shared<T, __gnu_cxx::_S_single>(); }
#else
	template <typename T>
	using Local = std::shared_ptr<T>;
	template <typename T>
	static Local<T> MakeLocal() { return std::make_shared<T>(); }
#endif

	// GPU memory that outlives its owner until the GPU is done with it
	struct STORAGE
	{
		~STORAGE();
		CGSH_Gxm* owner = nullptr;
		void* data = nullptr;
		uint32 lastUse = 0; // frame number of the last draw reading it
	};
	typedef Local<STORAGE> StoragePtr;

	struct TARGET
	{
		uint32 basePtr = 0, width = 0, psm = 0;
		uint32 height = 0;  // rows in use, whole pages
		uint32 lastUse = 0; // frame number
		uint32* pixels = nullptr;
		void* Memory() const { return pixels; }
		SceGxmColorSurface surface;
		SceGxmTexture texture;
		CGsCachedArea area; // pages the game overwrote by transfers
		bool drawn = false;
		uint32 drawnAt = 0; // draw call count
		bool isNews = false; // drawn since it was last shown
		uint32 usedAt = 0;  // last draw, transfer or display (m_uses)
		uint32 seen = 0;    // transfers it knows of (m_notes)
		// cleared through a depth buffer at the same address, see SplitClear
		bool cleared = false;
		uint32 clearRows = 0, clearColor[2] = {};
	};
	typedef Local<TARGET> TargetPtr;

	struct DEPTH
	{
		uint32 basePtr = 0, width = 0;
		uint32 lastUse = 0;
		uint32 usedAt = 0;      // last draw that tested or wrote it (m_uses)
		uint32 rows = 0;        // drawn with it so far
		uint32 mask = 0;        // bits of a value, and what 1.0 stands for
		float scale = 0;
		void* mem = nullptr;
		void* Memory() const { return mem; }
		SceGxmDepthStencilSurface surface;
	};
	typedef Local<DEPTH> DepthPtr;

	// Its place in the program's default buffer, found by having GXM write it once somewhere else: writing there costs
	// less than the call.
	struct UNIFORM
	{
		const SceGxmProgramParameter* param = nullptr;
		int offset = -1; // in floats; -1: not as it is given
		void Find(const SceGxmProgram*, const char* name, uint32 floats);
		// floats: by four
		void Set(float* buffer, const float* values, uint32 floats) const
		{
			if(offset >= 0)
				for(uint32 i = 0; i < floats; i += 4) vst1q_f32(buffer + offset + i, vld1q_f32(values + i));
			else if(param)
				sceGxmSetUniformDataF(buffer, param, 0, floats, values);
		}
	};
	enum FRAGMENT_UNIFORM { TEX_SIZE, CLAMP_AT, MISC, FOG, BLEND_AB, BLEND_CD, SCISSOR_AT, MASK, FRAGMENT_UNIFORMS };

	struct FRAGMENT
	{
		Gxm::SHADER shader;
		UNIFORM uniforms[FRAGMENT_UNIFORMS];
		uint32 uniformBytes = 0;
		CKeyMap<uint32, SceGxmFragmentProgram*> programs; // by colour write mask and fixed blending
	};

	struct FRAME_DATA
	{
		uint8* vertices;
		uint16* indices;
		uint32 fence = 0;
	};

	struct BATCH_STATE
	{
		bool valid = false;
		uint64 prim, test, frame, alpha, zbuf, tex0, tex1, texa, clamp, fogcol, scissor;
	};

	void VertexKick(uint8, uint64);
	void PackedVertices(const PACKED_VERTEX*, uint32 count);
	void GpuStrip(const GPU_STRIP&);
	bool DrawGpuStrip(const GPU_STRIP&);
	void NeedCpuBatch();
	bool SetVertexUniforms(uint32 kind, float width, float depthScale);
	bool NewGpuBatch(uint32 kind, const void* vertices, uint32 count, uint32 stride, uint32 slot, uint32& first);
	void AppendTriangles(const uint32* triangles, uint32 words, uint32 first, bool fan);
	// Lists of triangles that came at least twice, from vertex 0 on: they stay in the memory of the GPU. A list only depends on the bits
	// that ask for the triangles, so these are its name: nothing to forget when a model goes away.
	struct INDEX_LIST
	{
		uint32 bits[16];
		uint16* at = nullptr;
		uint32 words = 0, count = 0, lastUse = 0;
	};
	enum { INDEX_LISTS = 4096, INDEX_AREAS = 6, INDEX_AREA = 512 * 1024 };
	const INDEX_LIST* FindIndexList(const uint32* triangles, uint32 words);
	std::vector<INDEX_LIST> m_indexLists; // two places for each
	std::vector<uint32> m_indexSeen;
	uint16* m_indexAreas[INDEX_AREAS] = {};
	uint32 m_indexAreaUse[INDEX_AREAS] = {}, m_indexArea = 0, m_indexAreaUsed = 0; // the last image that drew from each
	const uint16* m_batchList = nullptr; // the triangles of the batch being built, when they are one of these
	void AppendQuads(uint32 count, uint32 first);
	bool DrawGpuMesh(const GPU_MESH&);
	bool DrawGpuBoxes(const GPU_MESH&);
	void CopyBoxes(const GPU_MESH&);
	bool DrawVolumes(const GPU_MESH&);
	void CopyVolumes(const GPU_MESH&);
	void ShadowVolumes(uint32 vertices);
	void GpuMesh(const GPU_MESH&);
	void MeshConstants(const void*, uint32 slot);
	void Assemble(bool draw);
	uint16 PushVertex(const VERTEX&, uint32 color);
	void PushSprite();
	void PushLine();
	void UpdateState();
	void Flush();
	bool IsConversion() const;
	void ConvertSprite();
	void Converted(uint32 lo, uint32 hi);
	void ApplyConversions();

	void NextFrame();
	void RingFull();
	void EndScene();
	void InitShadows();
	bool ShadowPass(uint32 firstVertex, uint32 firstIndex, uint32 indices);
	bool OpenShadows();
	void CloseShadows();
	void ShadowQuad(uint32 corners, SceGxmFragmentProgram* program, const SceGxmTexture* texture);
	bool BeginScene(const TargetPtr&, const DepthPtr&, uint32 clearedRows = 0); // of the depth, by the first draw
	void SetTargetMemory(TARGET&, void*);
	TargetPtr FindTarget(uint32 basePtr, uint32 width, uint32 psm, bool create);
	DepthPtr FindDepth(uint32 basePtr, uint32 width);
	SceGxmRenderTarget* GetRenderTarget(uint32 width, uint32 height, SceGxmMultisampleMode = SCE_GXM_MULTISAMPLE_NONE);
	void RefreshTarget(const TargetPtr&, uint32 maxY);
	void FillTarget(const TargetPtr&);
	bool ClearRectangle(uint32 firstVertex, uint32 width, uint32& rows, uint32& indices, bool& colorOnly);
	void DiscardTarget(const TargetPtr&, uint32 y1);
	void InvalidateTargets(uint32 address, uint32 size);
	void LookAtNotes(const TargetPtr&);
	bool IsDrawn(uint32 address, uint32 size);
	void RecycleTargets();
	FRAGMENT* GetFragment(const GS_FS_KEY&);
	// GXM's own blending for (A - B) * C + D, see gs_shaders.h
	struct FIXED_BLEND
	{
		uint32 func, src, dst;
		float one, c, alphaIsC; // uBlendAB
	};
	static FIXED_BLEND GetFixedBlend(const ALPHA&);
	SceGxmFragmentProgram* GetFragmentProgram(FRAGMENT*, uint32 mask, const FIXED_BLEND* = nullptr);
	bool m_fixedBlend = false;

	bool SetupTexture(const TEX0&, SceGxmTexture&, float scale[2]);
	void DecodeTexture(const TEX0&, uint8* dst, uint32 stride, uint32 x, uint32 y, uint32 w, uint32 h);
	// Room for palettes in the memory of the GPU, and the last image that read what was there: 16 colours, 256 colours
	struct PALETTE_ROOM
	{
		void* at;
		uint32 lastUse;
	};
	std::deque<PALETTE_ROOM> m_paletteRooms[2]; // before all that has palettes: they give their room back
	struct COLORS // a palette, one for each content
	{
		std::array<uint32, 256> entries;
		uint64 hash = 0;
		uint32 count = 0;
		uint32 lastUse = 0;  // frame number
		void* slot = nullptr; // where the GPU reads it, from the first time that it does
		std::deque<PALETTE_ROOM>* home = nullptr;
		uint32 slotUse = 0;
		COLORS() = default;
		COLORS(const COLORS&) = delete;
		~COLORS()
		{
			if(slot) home->push_back({slot, slotUse});
		}
	};
	typedef Local<COLORS> ColorsPtr;
	void* GetPalette(const TEX0&);

	// The game loads the palette buffer before each draw, over a thousand times per picture, from the same few places.
	// What was read from one is right as long as its blocks have not been written: m_versions counts that. The buffer
	// itself (m_pCLUT) is only filled when something reads it.
	void SyncCLUT(const TEX0&) override;
	ColorsPtr GetColors(const TEX0&); // as the palette buffer is
	ColorsPtr ShareColors(const TEX0&);
	void ApplyLoads();
	void ForgetPalettes();
	static bool IsPalette8(uint32 psm) { return psm == PSMT8 || psm == PSMT8H; }
	static uint32 PaletteKind(const TEX0& tex0) { return IsPalette8(tex0.nPsm) | tex0.nCPSM << 1 | tex0.nCSA << 5; }
	struct LOAD
	{
		uint32 kind = ~0u;
		ColorsPtr colors;
	};
	LOAD m_lastLoad;                // of the palette buffer
	std::vector<LOAD> m_loads;      // those it has not seen yet
	struct SEEN_PALETTE
	{
		uint32 key = ~0u;
		uint32 versions[4];
		ColorsPtr colors;
	};
	enum { SEEN_PALETTES = 1024, MOST_COLORS = 2048 };
	std::vector<SEEN_PALETTE> m_seenPalettes = std::vector<SEEN_PALETTE>(SEEN_PALETTES);
	CKeyMap<uint64, ColorsPtr> m_colors; // by content
	CKeyMap<uint64, ColorsPtr> m_colorsFrom; // by the content of the uploads they are read from, and the places
	bool PackedStrip(const PACKED_VERTEX*, uint32 count);
	bool ConvertBlock();
	const RegisterWrite* ConvertRun(const RegisterWrite*, const RegisterWrite* end);
	bool SetPalette(const TEX0&, SceGxmTexture&);
	void* AllocTexture(uint32 bytes);
	void CollectGarbage(bool wait);
	void Present(const TargetPtr&, float u1, float v1);

	bool m_ready = false;

	// programs
	Gxm::SHADER m_vsShader, m_presentVs, m_presentFs;
	SceGxmVertexProgram* m_vertexProgram = nullptr;
	SceGxmVertexProgram* m_stripProgram = nullptr; // the same one, for GPU_VERTEX
	Gxm::SHADER m_meshVs;
	SceGxmVertexProgram* m_meshPrograms[2] = {}; // for MESH_VERTEX, positions with a sign or not
	Gxm::SHADER m_sceneVs;
	Gxm::SHADER m_peopleVs, m_buildingVs, m_mirrorVs;
	SceGxmVertexProgram* m_sceneProgram = nullptr;
	Gxm::SHADER m_boxVs;
	SceGxmVertexProgram* m_boxProgram = nullptr;
	SceGxmVertexProgram *m_peopleProgram = nullptr, *m_buildingProgram = nullptr, *m_mirrorProgram = nullptr;
	struct BOX_TABLES* m_boxTables = nullptr; // for the GPU
	struct MESH_PARAMS
	{
		UNIFORM scale, depth, place, fogs, mesh;
	} m_params, m_meshParams, m_sceneParams, m_boxParams, m_peopleParams, m_buildingParams, m_mirrorParams;
	const MESH_PARAMS& GetParams(uint32 kind) const { return kind < KIND_MESH ? m_params : kind == KIND_BOXES ? m_boxParams : kind == KIND_PEOPLE ? m_peopleParams : kind == KIND_BUILDING ? m_buildingParams : kind == KIND_MIRROR ? m_mirrorParams : kind == KIND_SCENE ? m_sceneParams : m_meshParams; }
	SceGxmVertexProgram* m_presentVertexProgram = nullptr;
	SceGxmFragmentProgram* m_presentFragmentProgram = nullptr;
	// What GXM was told last: only what changes is told again. Forgotten at the start of a scene and after the draws that
	// do not go through Flush.
	struct TOLD
	{
		int depthFunc = -1, depthWrite = -1;
		uint32 clip[4] = {~0u, 0, 0, 0};
		const SceGxmVertexProgram* vertexProgram = nullptr; // with the uniforms that follow
		const SceGxmFragmentProgram* fragmentProgram = nullptr;
		alignas(16) float vertex[4][4], fragment[FRAGMENT_UNIFORMS][4];
		uint32 meshSerial = 0;
		SceGxmTexture texture;
		bool textureKnown = false, vertexUniforms = false, fragmentUniforms = false;
	} m_told;
	// What the registers of the last draws came to: from one draw to the next, only the texture or the model changes, or two kinds of draws take turns
	struct LAST_DRAW
	{
		bool valid = false, depthWrite;
		uint32 texKey, width, bottom, mask;
		BATCH_STATE state;
		GS_FS_KEY key;
		FIXED_BLEND fixedBlend;
		FRAGMENT* fragment;
		SceGxmFragmentProgram* program;
	} m_lastDraws[64];
	const LAST_DRAW* m_last = nullptr; // the one that what follows is about
	bool m_lastPartS = false, m_lastPartT = false;
	uint32 m_lastTexWidth = 0, m_lastTexHeight = 0;
	float m_lastScale[2] = {};
	uint32 m_meshSerial = 0, m_meshSerials[2] = {}; // of the constants in each slot
	CKeyMap<uint32, std::unique_ptr<FRAGMENT>> m_fragments;
	FRAGMENT m_smoke[2]; // the programs of smoke, fire and halos: GS_SMOKE_FS, GS_SMOKE_TEST_FS

	// screen
	void* m_screen[Gxm::SCREEN_BUFFERS] = {};
	SceGxmColorSurface m_screenSurface[Gxm::SCREEN_BUFFERS];
	SceGxmSyncObject* m_screenSync[Gxm::SCREEN_BUFFERS] = {};
	uint32 m_front = 0, m_back = 1;
	Gxm::SHADER m_menuFs;
	SceGxmFragmentProgram* m_menuFragmentProgram = nullptr;

	// The shadows of the buildings, see ShadowPass
	struct SHADOWS
	{
		enum STAGE { NONE, DEPTHS, VOLUMES, MASK, APPLY };
		uint32 stage = NONE;
		uint32 from = 0, base = 0; // the depths of the image, and the picture where the game makes the shadows
		bool ready = false, open = false, any = false;
		Gxm::SHADER depthFs, moreVs, lessVs, volumeVs, maskFs, softFs;
		SceGxmVertexProgram *more = nullptr, *less = nullptr, *volume = nullptr;
		UNIFORM place; // of volume
		uint16* order = nullptr; // 0, 1, 2... up to VOLUMES_MOST
		SceGxmFragmentProgram *depth = nullptr, *none = nullptr, *mask = nullptr, *soft = nullptr;
		SceGxmDepthStencilSurface surface;
		SceGxmColorSurface maskSurface, softSurface;
		SceGxmTexture maskTexture, softTexture;
		void* pixels[2] = {};
		uint8* corners = nullptr; // four squares, then the indices
	} m_shadows;
	SceGxmTexture m_menuTextures[2]; // menu.h
	void InitMenu();
	void DrawMenu();
	void ChangeSmooth(int);
	void GpuBench();
	SceGxmDepthStencilSurface m_noDepth;

	// frames
	FRAME_DATA m_frames[FRAMES];
	uint32 m_frameNumber = 1; // of the frame being built
	uint32 m_doneFrame = 0;   // last frame the GPU finished
	uint32 m_vertexPos = 0, m_indexPos = 0;
	volatile unsigned* m_fenceAddress = nullptr;
	std::vector<std::pair<void*, uint32>> m_garbage;

	// targets
	std::vector<TargetPtr> m_targets;
	// what was transferred, hundreds of times for a picture: only noted, a target looks at it when it is used
	enum { NOTES = 1024 };
	uint32 m_noteLo[NOTES], m_noteHi[NOTES], m_noteUse[NOTES], m_notes = 0;
	std::vector<DepthPtr> m_depths;
	std::unordered_map<uint32, SceGxmRenderTarget*> m_renderTargets;
	TargetPtr m_sceneTarget;
	DepthPtr m_sceneDepth;
	bool m_inScene = false;
	uint64 m_presentKey = 0;
	uint32 m_uses = 0; // which of a target and a depth buffer at one address is the current one
	bool m_drawnSincePresent = false;
	uint32 m_flipsHeld = 0, m_flipsSame = 0, m_presentedAt = 0;

	CTextureCache<StoragePtr> m_textures;

	// What the game uploads, by content: it sends the same few hundred textures again and again (98 % of the
	// uploads in the city). A texture used as it was sent is read by the GPU from its CONTENT and never goes
	// through GS memory; whatever reads GS memory calls Touch... first, which stores what is still pending there.
	struct CONTENT
	{
		uint32 psm = 0, w = 0, h = 0, bytes = 0;
		uint64 hash = 0;
		std::unique_ptr<uint8[]> data; // as sent
		StoragePtr handle;             // for the GPU, made at the first use
		uint32 lastUse = 0;            // frame number
		uint32 records = 0;            // places where it is
	};
	// The game keeps most of its textures compressed: an image of 8 bits where each texel stands for 2 x 2 texels
	// of a palette of its own. It has the GS unpack them for each picture ("conversions": 8-bit texels drawn through
	// that palette, the colours being the texels of the real texture). Nothing is done until the result is read. It
	// nearly always is as a texture seen in the picture before: the same source, palette and places.
	struct RECORD // an upload or a conversion, for the blocks of GS memory that are still its own
	{
		uint32 ptr = 0, bw = 0, x = 0, y = 0;
		CONTENT* content = nullptr;
		ColorsPtr colors; // of a conversion; the content is its source, m_place / 4 the block of it, m_place % 4 the quarter
		uint64 key = 0;                       // of those two; of an upload, of its content
		bool whole = false; // it covers whole blocks
		uint32 blocks = 0, owned = 0;
	};
	enum TOUCH
	{
		READ,
		WRITE,
		REPLACE, // all of the block
	};
	enum
	{
		BLOCKS = RAMSIZE / 256,
		CONTENT_BYTES = 10 * 1024 * 1024, // what is kept as sent, before old ones are dropped
	};
	bool TransferContent(const BITBLTBUF&, uint32 x, uint32 y, uint32 w, uint32 h, const uint8* data, uint32 length);
	bool IsFilmPiece(uint32 ptr, uint32 bw, uint32 x, uint32 y);
	struct // the square of 16x16 sent last, how many in a row, where the next one should go
	{
		uint32 ptr = ~0u, bw = 0, x = 0, y = 0, count = 0, nextX = 0, nextY = 0;
		bool now = false; // the one being sent is one of them
	} m_film;
	bool TransferWrite24(const BITBLTBUF&, uint32 x, uint32 y, uint32 w, const uint8* data, uint32 length);
	bool SetupContent(const TEX0&, uint32 width, uint32 height, SceGxmTexture&);
	uint32 NewRecord();
	uint32 CollectRecords(); // gives back those that were lost; how many were wrong
	bool ConvertLater(uint32 from, uint32 to, uint32 quarter);
	void SetupConverted(const TEX0&, uint32 width, uint32 height);
	void StoreBlock(uint32 block);
	static void ContentBlock(const CONTENT&, uint32 place, uint8* to);
	void Detach(uint32 block);
	void LoseBlocks(uint32 record, uint32 count);
	void Forget(uint32 record);
	void ForgetUploads();
	static bool WholeBlocks(uint32 psm, uint32 x, uint32 y, uint32 w, uint32 h);
	static bool IsPalette(uint32 psm, uint32 x, uint32 y, uint32 w, uint32 h);
	void TouchBlock(uint32 block, TOUCH);
	void TouchRange(uint32 address, uint32 size, TOUCH);
	void TouchPixels(uint32 psm, uint32 ptr, uint32 bw, uint32 x, uint32 y, uint32 w, uint32 h, bool write, bool replace = false);
	void DropContents();
	CKeyMap<uint64, std::unique_ptr<CONTENT>> m_contents;
	enum { KNOWN_IMAGES = 4096 };
	std::atomic<uint32> m_knownImages[KNOWN_IMAGES] = {}; // half of the hash of those above, by the other half, for the other threads
	// the images sent from the PS2's memory, by place: see HashImage
	struct SEEN_IMAGE
	{
		std::atomic<bool> busy;
		uint8 next, suspect; // the part to look at; times left to look at everything
		uint32 place, length;
		uint64 hash;
		uint16 parts[16];
	};
	enum { SEEN_BITS = 12 };
	SEEN_IMAGE m_seenImages[1 << SEEN_BITS] = {};
	uint32 m_contentBytes = 0;
	std::vector<RECORD> m_records = std::vector<RECORD>(1); // 0: none
	std::vector<uint16> m_freeRecords;
	std::vector<uint16> m_blockList; // of the upload being taken (TransferContent)
	std::array<uint16, BLOCKS> m_owner = {}; // record of each block
	std::array<uint16, BLOCKS> m_place = {}; // which one of the record's
	std::array<uint32, BLOCKS> m_versions = {}; // times each block was written
	std::array<uint8, BLOCKS> m_unstored = {};   // 1: GS memory does not have it yet
	uint32 m_unstoredCount = 0;

	// batch being built
	BATCH_STATE m_state;
	uint32 m_batchVertex = 0, m_batchIndex = 0, m_batchVertices = 0, m_batchIndices = 0;
	enum KIND : uint32
	{
		KIND_CPU,
		KIND_STRIPS,        // GPU_VERTEX, written by other threads
		KIND_MESH,          // MESH_VERTEX, the same
		KIND_MESH_UNSIGNED,
		KIND_SCENE,
		KIND_BOXES,         // BOX_DATA, one drawing for each set
		KIND_PEOPLE,        // the same: each has its bones
		KIND_BUILDING,
		KIND_MIRROR,
		KIND_VOLUMES,       // VOLUME_VERTEX, without indices: the shadows
	};
	uint32 m_batchKind = KIND_CPU;
	const void* m_batchFrom = nullptr; // the first vertex of the two others
	const void* m_batchBones = nullptr; // KIND_PEOPLE
	uint32 m_batchSlot = 0;            // the meshes' constants
	MESH_CONSTANTS m_meshConstants[2];
	uint32 m_batchFog = 0;                     // and their fog and offset
	float m_batchOffsetX = 0, m_batchOffsetY = 0;
	// memory for those: free, or used by the GPU until a frame is done
	enum { VERTEX_AREAS = 448 }; // 28 MB: two pictures in the making, two on the GPU
	std::mutex m_vertexAreaMutex;
	std::vector<GPU_VERTEX*> m_freeVertexAreas;
	std::atomic<uint32> m_vertexAreasShort{0};
	std::vector<std::pair<GPU_VERTEX*, uint32>> m_usedVertexAreas; // of the GS thread
	float m_offsetX = 0, m_offsetY = 0, m_depthScale = 1;
	bool m_converting = false;
	bool m_stateDirty = true; // a register UpdateState looks at was written
	bool m_useUV = false;     // of the current state
	float m_texelW = 1, m_texelH = 1;

	// palette conversions: the palette in use, and the memory written but not yet declared
	uint64 m_convertClutKey = ~0ULL;
	ColorsPtr m_convertColors;                     // that palette
	uint32 m_convertRecord = 0;                    // the last one
	// The game unpacks a texture over its source, from the end to the start: the last blocks replace those they are
	// made from. The GS still has the source in its texture buffer. Here, what those blocks were:
	struct REPLACED
	{
		uint32 block;
		CONTENT* content; // nullptr: raw
		uint32 place;
		alignas(16) uint8 raw[256];
	};
	enum { MOST_REPLACED = 128 };
	std::array<uint16, MOST_REPLACED> m_replacedBlock = {}; // the block of each one
	std::array<uint8, BLOCKS> m_replacedAt = {};            // and which one a block is, if it is one
	std::vector<REPLACED> m_replaced = std::vector<REPLACED>(MOST_REPLACED);
	uint32 m_replacedCount = 0;
	uint64 m_replacedKey = 0; // the texture and the palette they are of
	const REPLACED* FindReplaced(uint32 block) const
	{
		const uint32 i = m_replacedAt[block];
		return i < m_replacedCount && m_replacedBlock[i] == block ? &m_replaced[i] : nullptr;
	}
	REPLACED& AddReplaced(uint32 block)
	{
		const uint32 i = m_replacedCount++;
		m_replacedAt[block] = static_cast<uint8>(i), m_replacedBlock[i] = static_cast<uint16>(block);
		m_replaced[i].block = block;
		return m_replaced[i];
	}
	uint32 m_clutSerial = 0; // changes with the contents of the palette buffer
	std::vector<std::pair<uint32, uint32>> m_converted;
	struct BOX // what the batch covers
	{
		bool sprites = false; // only sprites so far: the box and the area count
		bool uniform = false; // of the same colour and depth
		uint32 color = 0, z = 0;
		float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, area = 0;
	} m_box;
	struct { uint32 color, z, firstIndex; } m_clear; // the clear being drawn
	uint32 m_clearMethod = 0; // how GXM accepts a clear of the depth alone
	bool m_clearSaid = false;

	// primitive assembly
	uint32 m_primType = PRIM_INVALID;
	uint64 m_primMode = 0;
	struct HELD : public VERTEX
	{
		uint32 serial = 0; // if current, index is its place in the vertex buffer
		uint16 index = 0;
	};
	HELD m_held[3];
	HELD* m_vtx[3] = {&m_held[0], &m_held[1], &m_held[2]};
	uint32 m_vtxCount = 0; // vertices held in m_vtx, oldest first
	uint32 m_shareSerial = 1;

	STATS m_stats = {};
};
