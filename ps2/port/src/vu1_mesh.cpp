// The strips of hand0338.c whose program the GPU does (GS_MESH_VS): here, only what the program receives goes to it.
// And the models made of nothing else (HOST_MODEL, called by CVif1::ReceiveModel): a piece of list that never changes, so
// that what the GPU needs is made once, and stays in its memory. Two units, each on its thread, each with its own models.
#include <algorithm>
#include <arm_neon.h>
#include <cstring>
#include <atomic>
#include <iterator>
#include <string>
#include "ee/GIF.h"
#include "ee/HostModel.h"
#include "ee/Vif.h"
#include "ee/Vpu.h"
#include "FrameDump.h"
#include "gxm_core.h"
#include "vu1_scene.h"
#include "vu1_people.h"
#include "vu1_building.h"
#include "vu1_box_model.h"
extern "C"
{
#include "../vu1/vu_rt.h"
void vu_mesh_constants(const vu_state*, const uint32_t* mem, float32x4_t* constants);
void vu_hand0338(vu_state*, uint32_t*, uint32_t);
void vu_mesh_constants0268(const vu_state*, const uint32_t* mem, float32x4_t* constants);
void vu_hand0268(vu_state*, uint32_t*, uint32_t);
void vu_ground_constants(const vu_state*, int pass, float32x4_t* constants);
void vu_hand0de8(vu_state*, uint32_t*, uint32_t);
void vu_auto_0018_d8207d92(vu_state*, uint32_t*, uint32_t);
void vu_hand0298(vu_state*, uint32_t*, uint32_t);
void vu_auto_1720_2c72fdef(vu_state*, uint32_t*, uint32_t);
void vu_auto_17a0_4f459d70(vu_state*, uint32_t*, uint32_t);
}

// vu1_native.cpp
CVpu& HostVu1Unit(vu_state*);
bool HostVu1IsNext(CVpu&, uint32 address, void (*run)(vu_state*, uint32_t*, uint32_t));
bool HostVu1Has(CVpu&, uint32 address, void (*run)(vu_state*, uint32_t*, uint32_t));
vu_state& HostVu1Registers(CVpu&);
bool HostVu1Run(CVpu&, MIPSSTATE&, const uint8* micro, uint8* mem, uint32 address);
extern int g_hostMeshes; // GSH_Gxm.cpp; 2: no models kept; 3: to test, little room and models that seem to change
int g_hostBoxes = 1; // models of boxes too
int g_hostPeople = 1; // and of the people in the streets
int g_hostWalls = 1; // and of the buildings of program 0000a

typedef CGSHandler::MESH_VERTEX MESH_VERTEX;
typedef CGSHandler::MESH_CONSTANTS MESH_CONSTANTS;
typedef void (*VU1_RUN)(vu_state*, uint32_t*, uint32_t);
VU1_RUN g_modelProgram[2] = {};
uint32 g_modelScene[2] = {}; // number in vu1_scene.cpp + 1, when it is of scenery
enum { PEOPLE_SCENE = 0xFF }; // the people in the streets: vu1_people.cpp
// The programs whose models can be kept
static const struct MESH_PROGRAM
{
	uint16 start;
	VU1_RUN run;
	void (*constants)(const vu_state*, const uint32_t* mem, float32x4_t* constants);
	uint32 integers; // changed by it, from vi1 on
	struct { uint8 reg, words; } leaves[3]; // vector registers, 1 for x to 8 for w: they come from the piece only
	uint32 leastVertex; // bytes in the list
	bool ground;
} g_meshPrograms[] = {
    {0x0288, vu_hand0338, vu_mesh_constants, 6, {{1, 3}, {10, 14}, {18, 15}}, 10, false}, // position 3, colour 2, normal 2, ST 2, end of triangle 1
    {0x0268, vu_hand0268, vu_mesh_constants0268, 7, {{11, 15}}, 8, false}, // no normal
    {0x0cd0, vu_hand0de8, nullptr, 11, {{10, 14}, {15, 15}, {16, 15}}, 7, true}, // position 4, ST 2, end of triangle 1
};
extern "C" int g_hostMeshPause;
int g_hostMeshPause = 0; // set by main.cpp for a while, to compare: all as if there were no GS_MESH_VS
enum
{
	AREA_VERTICES = CGSHandler::VERTEX_AREA_SIZE * 2,
	MOST_AREAS = 64, // 4 MB for each unit
	PART = 128,      // bytes of a piece in one of the sums
	SHIFT = 16384,   // for a model from -16384 to 49151, see HOST_MODEL
};
extern std::atomic<uint32> g_hostListNumber; // Ee_SubSystem.cpp
static struct STORE
{
	// When there is no more room one area is taken back, the one that is the least useful, and what was in it is made again when
	// it is seen again. All of them at once, as it was up to 0.46, took 50 to 70 ms out of an image each 15 s.
	struct AREA
	{
		CGSHandler::GPU_VERTEX* data = nullptr;
		uint32 number = 0; // never the same twice; its place in areas is in the low bits
		uint32 list = 0, now = 0, before = 0; // the last list that drew something from it, how many vertices, and in the one before
	};
	enum { PLACE_BITS = 6 };
	std::vector<AREA> areas;
	int last = -1; // the one that is being filled
	uint32 next = 1, first = 0; // number for the next one; of the first one that the model being kept is in. Both without the place
	uint32 used = 0; // vertices, in the last one
	uint32 Number() const { return areas[last].number; }
	MESH_VERTEX* End() const { return reinterpret_cast<MESH_VERTEX*>(areas[last].data) + used; }
	bool Has(uint32 number) const
	{
		const uint32 place = number & ((1 << PLACE_BITS) - 1);
		return place < areas.size() && areas[place].number == number;
	}
	void Use(uint32 number, uint32 count)
	{
		auto& area = areas[number & ((1 << PLACE_BITS) - 1)];
		const uint32 list = g_hostListNumber.load(std::memory_order_relaxed);
		if(area.list != list) area.before = area.list + 1 == list ? area.now : 0, area.now = 0, area.list = list;
		area.now += count;
	}
	bool NewArea(CGIF& gif, uint32 before); // before: older ones only can be taken back
	// the model being kept
	HOST_MODEL* model = nullptr;
	bool good = false;
	MESH_VERTEX* out = nullptr;
	uint32 room = 0;
	int32 lowest = 0, highest = 0;
	CVpu* vpu = nullptr;
	bool full = false;
	std::vector<uint32> seen;
	std::vector<BOX_DATA> boxes;
} g_stores[2];
std::atomic<uint32> g_hostModelsMade, g_hostStoresEmptied; // since the start, for images.cpp
static std::atomic<uint32> g_drawn, g_made, g_changed, g_refused, g_emptied, g_boxModels, g_boxes, g_people, g_peopleCut, g_buildings, g_buildingsNear, g_buildingsMade;

extern std::atomic<uint32> g_hostModelsForgotten; // Vif1.cpp
std::string HostModelReport()
{
	char text[420];
	const uint32 people = g_people.exchange(0), cut = g_peopleCut.exchange(0);
	const uint32 boxModels = g_boxModels.exchange(0), boxes = g_boxes.exchange(0);
	snprintf(text, sizeof(text), "%u models drawn as they were kept (%u of boxes: %u boxes; %u of people, %u too near the edge), %u buildings (%u made, %u too near), %u made, %u refused, %u changed, %u areas of the store taken back, %u KB, %u forgotten since the start",
	         g_drawn.exchange(0), boxModels, boxes, people, cut, g_buildings.exchange(0), g_buildingsMade.exchange(0), g_buildingsNear.exchange(0), g_made.exchange(0), g_refused.exchange(0), g_changed.exchange(0), g_emptied.exchange(0), static_cast<unsigned>((g_stores[0].areas.size() + g_stores[1].areas.size()) * 64), g_hostModelsForgotten.load());
	return text;
}

void HostModelOther(unsigned unit) { g_stores[unit].good = false; }

//--------------------------------------------------------------- the scenery (vu1_scene.cpp)
static_assert(sizeof(SCENE_VERTEX) == sizeof(MESH_VERTEX) && SCENE_CONSTANTS == MESH_CONSTANTS::COUNT);
void SceneSendState(vu_state& s, uint32 address) { HostVu1Unit(&s).ProcessXgKick(address); }
void SceneSendPacket(vu_state& s, const uint32* packet, uint32 quadwords)
{
	CGsPacketMetadata metadata;
	metadata.pathIndex = 1;
	HostVu1Unit(&s).GetGif().ProcessSinglePacket(reinterpret_cast<const uint8*>(packet), quadwords * 16, 0, quadwords * 16, metadata);
}
void SceneSendMesh(vu_state& s, uint32 count, const uint32* triangles, const float32x4_t* constants, const SCENE_VERTEX* vertices)
{
	HostVu1Unit(&s).GetGif().WriteMesh(count, triangles, CGSHandler::GPU_MESH::SCENERY, *reinterpret_cast<const MESH_CONSTANTS*>(constants), reinterpret_cast<const MESH_VERTEX*>(vertices));
}
// Before each run of a program, when a model of scenery is being kept
void HostSceneRun(unsigned unit, VU1_RUN run, const uint32* memory, uint32 address)
{
	if(g_modelScene[unit] == PEOPLE_SCENE)
	{
		auto& store = g_stores[unit];
		if(run != vu_auto_1720_2c72fdef && run != vu_auto_17a0_4f459d70) store.good = false;
		if(store.good) store.good = PeopleRecordRun(unit, HostVu1Registers(*store.vpu), memory, address);
		return;
	}
	const unsigned scene = g_modelScene[unit] - 1;
	if(run != SceneCode(scene, 0).run && run != SceneCode(scene, 1).run) HostModelOther(unit);
	if(g_stores[unit].good) SceneRecordRun(unit, memory);
}

// Two vertices. stn: ST, normal, and the place of XYZ2, whose fourth word says whether a triangle ends there; pc: position, colour.
// What does not fit in a MESH_VERTEX shows in range.
struct RANGE
{
	int32x4_t lowest, highest; // of the positions
	int32x2_t lowestSt, highestSt;
	uint16x4_t others; // all the bits of the colours and normals
	int32x4_t shift;   // taken from the positions
};
static inline __attribute__((always_inline)) void TwoVertices(const uint32* stn, const uint32* pc, uint8* out, RANGE& range, uint32x2_t lastWord)
{
	for(int i = 0; i < 2; i++)
	{
		const int32x4_t position = vsubq_s32(vld1q_s32(reinterpret_cast<const int32*>(pc) + i * 8), range.shift);
		const uint32x4_t color = vld1q_u32(pc + i * 8 + 4), normal = vld1q_u32(stn + i * 12 + 4);
		const int32x2_t st = vld1_s32(reinterpret_cast<const int32*>(stn) + i * 12);
		range.lowest = vminq_s32(range.lowest, position), range.highest = vmaxq_s32(range.highest, position);
		range.lowestSt = vmin_s32(range.lowestSt, st), range.highestSt = vmax_s32(range.highestSt, st);
		uint16x4_t normal16 = vmovn_u32(normal), color16 = vmovn_u32(color);
		// red, green, blue, normal's x
		color16 = vreinterpret_u16_u64(vsli_n_u64(vreinterpret_u64_u16(color16), vreinterpret_u64_u16(normal16), 48));
		const uint64x1_t bytes = vreinterpret_u64_u8(vmovn_u16(vcombine_u16(normal16, color16)));
		range.others = vorr_u16(range.others, vorr_u16(vreinterpret_u16_u64(vshl_n_u64(vreinterpret_u64_u16(normal16), 16)), color16));
		uint64x1_t low = vreinterpret_u64_u16(vmovn_u32(vreinterpretq_u32_s32(position)));
		low = vsli_n_u64(low, vshr_n_u64(bytes, 8), 48); // the normal's y and z after the position
		const uint32x2_t high = vbsl_u32(lastWord, vreinterpret_u32_u64(bytes), vreinterpret_u32_s16(vmovn_s32(vcombine_s32(st, st))));
		vst1q_u32(reinterpret_cast<uint32*>(out + i * 16), vcombine_u32(vreinterpret_u32_u64(low), high));
	}
}

// The vertices of a strip to where the GPU reads them. false: they do not fit
static bool Convert(const uint32* stn, const uint32* pc, uint8* out, int32 count, uint32* triangles, int32& lowest, int32& highest, int32 shift)
{
	RANGE range = {vdupq_n_s32(0), vdupq_n_s32(0), vdup_n_s32(0), vdup_n_s32(0), vdup_n_u16(0), vdupq_n_s32(shift)};
	const uint32x2_t lastWord = vcreate_u32(0xFFFFFFFF00000000ULL);
	for(int32 i = 0; i < count; i += 32)
	{
		const int32 last = std::min(count - i, 32);
		uint32 bits = 0;
		int32 k = 0;
		for(; k + 2 <= last; k += 2, stn += 24, pc += 16, out += 32)
		{
			__builtin_prefetch(stn + 48);
			TwoVertices(stn, pc, out, range, lastWord);
			bits = bits >> 1 | (~stn[11] & 0x8000) << 16;
			bits = bits >> 1 | (~stn[23] & 0x8000) << 16;
		}
		if(k < last)
		{
			uint32 stn2[24], pc2[16], out2[8];
			memcpy(stn2, stn, 48), memcpy(stn2 + 12, stn, 48), memcpy(pc2, pc, 32), memcpy(pc2 + 8, pc, 32);
			TwoVertices(stn2, pc2, reinterpret_cast<uint8*>(out2), range, lastWord);
			memcpy(out, out2, 16);
			bits = bits >> 1 | (~stn[11] & 0x8000) << 16;
			k++;
		}
		triangles[i / 32] = k < 32 ? bits >> (32 - k) : bits;
	}
	triangles[0] &= ~3u; // the first two end none

	// one move from NEON for each half of what there is to know: they are slow
	const int32x2_t zs = vtrn_s32(vget_high_s32(range.lowest), vget_high_s32(range.highest)).val[0]; // lowest z, highest z
	const int32x2_t low = vpmin_s32(vget_low_s32(range.lowest), vdup_lane_s32(zs, 0)), high = vpmax_s32(vget_low_s32(range.highest), vdup_lane_s32(zs, 1));
	const int32x2_t lowHigh = vtrn_s32(vpmin_s32(low, low), vpmax_s32(high, high)).val[0];
	const int32x4_t st = vcombine_s32(range.lowestSt, range.highestSt);
	const uint16x4_t stLost = vmovn_u32(vcgtq_u32(veorq_u32(vreinterpretq_u32_s32(st), vreinterpretq_u32_s32(vmovl_s16(vmovn_s32(st)))), vdupq_n_u32(0)));
	const uint64x1_t lost = vreinterpret_u64_u16(vorr_u16(vand_u16(range.others, vdup_n_u16(0xFF00)), stLost));
	const uint64 bounds = vget_lane_u64(vreinterpret_u64_s32(lowHigh), 0);
	lowest = static_cast<int32>(bounds), highest = static_cast<int32>(bounds >> 32);
	return !vget_lane_u64(lost, 0) && lowest >= (highest > 32767 ? 0 : -32768) && highest <= 65535;
}

// The constants for positions that SHIFT was taken from
static void Shift(float32x4_t* constants)
{
	const float shift = SHIFT * vgetq_lane_f32(constants[0], 0);
	constants[1] = vsetq_lane_f32(vgetq_lane_f32(constants[1], 2) + shift, constants[1], 2);
	constants[5] = vmlaq_n_f32(constants[5], vaddq_f32(vaddq_f32(constants[2], constants[3]), constants[4]), shift);
}

extern "C" int vu_mesh(vu_state* s, const uint32_t* mem, int32_t b, int32_t p, int32_t count, const float* constants)
{
	auto& vpu = HostVu1Unit(s);
	auto& store = g_stores[vpu.GetUnit()];
	const bool keep = store.model && store.good;
	store.good = false; // until this one is there
	b &= 0x3FF, p &= 0x3FF;
	// the areas go to the end of the memory without going round
	if(count < 3 || b + 1 + 3 * count > 0x400 || p + 2 * count > 0x400) return 0;
	if(vpu.GetVif().IsScanning()) return 0;
	auto& gif = vpu.GetGif();
	auto out = gif.OpenMesh(count);
	if(!out) return 0;
	if(keep && store.model->count + count > store.room) return 0;
	if(keep) out = store.out + store.model->count;
	uint32 triangles[CGSHandler::MESH_SIZE / 32];
	int32 lowest, highest;
	const bool shifted = keep && store.model->isShifted;
	if(!Convert(mem + (b + 1) * 4, mem + p * 4, reinterpret_cast<uint8*>(out), count, triangles, lowest, highest, shifted ? SHIFT : 0))
	{
		store.lowest = std::min(store.lowest, lowest), store.highest = std::max(store.highest, highest);
		return 0;
	}
	MESH_CONSTANTS moved;
	if(shifted)
	{
		memcpy(&moved, constants, sizeof(moved));
		Shift(reinterpret_cast<float32x4_t*>(&moved));
		constants = moved.values[0];
	}
	gif.WriteMesh(count, triangles, highest > 32767 ? CGSHandler::GPU_MESH::LIT_UNSIGNED : CGSHandler::GPU_MESH::LIT, *reinterpret_cast<const MESH_CONSTANTS*>(constants), keep ? out : nullptr);
	if(keep)
	{
		auto& model = *store.model;
		const uint32 shift = model.count % 32;
		model.triangles.resize((model.count + count + 31) / 32);
		for(int32 i = 0; i < count; i += 32)
		{
			const uint32 word = (model.count + i) / 32, bits = triangles[i / 32];
			model.triangles[word] |= bits << shift;
			if(shift && (bits >> (32 - shift))) model.triangles[word + 1] |= bits >> (32 - shift);
		}
		model.count += count;
		store.lowest = std::min(store.lowest, lowest), store.highest = std::max(store.highest, highest);
		store.good = true;
	}
	return 1;
}

//--------------------------------------------------------------- the ground (hand0de8.c)
SCENE_VERTEX* ScenePart(unsigned unit, HOST_MODEL& model, uint32 first, uint32 count)
{
	auto& store = g_stores[unit];
	if(count > AREA_VERTICES) return nullptr;
	if(!model.parts.empty() || store.used + count > AREA_VERTICES)
	{
		const uint32 before = store.used;
		if(!model.parts.empty()) store.used += (model.parts.back().count + 1) & ~1u; // for the models that come after, if this one fails
		if(!store.NewArea(store.vpu->GetGif(), store.first))
		{
			store.used = before;
			store.full = true;
			return nullptr;
		}
	}
	model.parts.push_back({store.End(), first, count, store.Number()});
	return reinterpret_cast<SCENE_VERTEX*>(store.End());
}

// All of the island's, flat, is sent for each image: 12 models that never change, drawn twice (textured, then the fog). The
// GPU does both, from one set of vertices. The program drops the triangles with a vertex out of the clip volume: here.

extern "C" void vu_ground(vu_state* s, const uint32_t* mem, int32_t b, int32_t p, int32_t count)
{
	auto& vpu = HostVu1Unit(s);
	auto& store = g_stores[vpu.GetUnit()];
	if(!store.model || !store.good) return;
	store.good = false; // until it is there
	auto& model = *store.model;
	b &= 0x3FF, p &= 0x3FF;
	if(count < 3 || count > AREA_VERTICES || b + 1 + 3 * count > 0x400 || p + count > 0x400 || vpu.GetVif().IsScanning()) return;
	if(model.parts.empty() || store.used + model.parts.back().count + count > AREA_VERTICES)
	{
		if(!model.parts.empty() || store.used + count > AREA_VERTICES)
		{
			const uint32 before = store.used;
			if(!model.parts.empty()) store.used += (model.parts.back().count + 1) & ~1u; // for the models that come after, if this one fails
			if(!store.NewArea(vpu.GetGif(), store.first))
			{
				store.used = before;
				store.full = true;
				return;
			}
		}
		model.count = (model.count + 31) & ~31u;
		model.parts.push_back({store.End(), model.count, 0, store.Number()});
	}
	auto& part = model.parts.back();
	auto out = const_cast<uint32*>(reinterpret_cast<const uint32*>(static_cast<const MESH_VERTEX*>(part.vertices) + part.count));
	model.places.resize((model.count + count) * 2);
	model.triangles.resize((model.count + count + 31) / 32);
	uint32 lost = 0;
	for(int32 i = 0; i < count; i++)
	{
		auto st = reinterpret_cast<const int32*>(mem + (b + 1 + 3 * i) * 4), place = reinterpret_cast<const int32*>(mem + (p + i) * 4);
		for(int a = 0; a < 2; a++) lost |= (st[a] != static_cast<int16>(st[a])) | (place[a] != static_cast<int16>(place[a]));
		const uint32 vertex[4] = {static_cast<uint16>(place[0]), static_cast<uint16>(place[1]), static_cast<uint16>(st[0]) | static_cast<uint32>(st[1]) << 16, 0x00010101};
		vst1q_u32(out + i * 4, vld1q_u32(vertex));
		const uint32 at = model.count + i;
		model.places[at * 2] = static_cast<int16>(place[0]), model.places[at * 2 + 1] = static_cast<int16>(place[1]);
		if(i >= 2 && !(st[11] & 0x8000)) model.triangles[at / 32] |= 1u << (at % 32);
	}
	if(lost) return;
	part.count += count, model.count += count;
	store.good = true;
}

// The triangles that hand0de8.c would draw, among those of the model. The same operations as there, in the same order.
static bool SeenGround(const vu_state& s, const HOST_MODEL& model, std::vector<uint32>& seen)
{
	const float32x4_t v3 = vmulq_n_f32(s.vf[3], 0.0f), v2 = s.vf[2], v4 = s.vf[4], v5 = s.vf[5];
	const float32x2_t scale = vget_low_f32(s.vf[10]);
	const float32x4_t x3 = vdupq_lane_f32(vget_low_f32(v3), 0), y3 = vdupq_lane_f32(vget_low_f32(v3), 1), z3 = vdupq_lane_f32(vget_high_f32(v3), 0), w3 = vdupq_lane_f32(vget_high_f32(v3), 1);
	const float32x4_t x5 = vdupq_lane_f32(vget_low_f32(v5), 0), y5 = vdupq_lane_f32(vget_low_f32(v5), 1), z5 = vdupq_lane_f32(vget_high_f32(v5), 0), w5 = vdupq_lane_f32(vget_high_f32(v5), 1);
	const auto out4 = [&](int16x4_t x16, int16x4_t z16) __attribute__((always_inline)) {
		const float32x4_t x = vmulq_lane_f32(vcvtq_f32_s32(vmovl_s16(x16)), scale, 0), z = vmulq_lane_f32(vcvtq_f32_s32(vmovl_s16(z16)), scale, 0);
		const float32x4_t cx = vaddq_f32(vmlaq_lane_f32(vmlaq_lane_f32(x3, x, vget_low_f32(v2), 0), z, vget_low_f32(v4), 0), x5);
		const float32x4_t cy = vaddq_f32(vmlaq_lane_f32(vmlaq_lane_f32(y3, x, vget_low_f32(v2), 1), z, vget_low_f32(v4), 1), y5);
		const float32x4_t cz = vaddq_f32(vmlaq_lane_f32(vmlaq_lane_f32(z3, x, vget_high_f32(v2), 0), z, vget_high_f32(v4), 0), z5);
		const float32x4_t cw = vaddq_f32(vmlaq_lane_f32(vmlaq_lane_f32(w3, x, vget_high_f32(v2), 1), z, vget_high_f32(v4), 1), w5);
		return vmovn_u32(vorrq_u32(vorrq_u32(vcagtq_f32(cx, cw), vcagtq_f32(cy, cw)), vcagtq_f32(cz, cw)));
	};
	const uint8x8_t weights = vcreate_u8(0x8040201008040201ULL);
	seen.resize(model.triangles.size());
	uint32 any = 0;
	for(const auto& part : model.parts)
	{
		uint32 before = 0; // the first two vertices of a part end no triangle
		const int16* place = model.places.data() + part.first * 2;
		for(uint32 i = part.first; i < part.first + part.count; i += 32)
		{
			uint8x8_t bytes[4];
			for(int k = 0; k < 4; k++, place += 16)
			{
				const int16x8x2_t xz = vld2q_s16(place);
				const uint16x8_t out = vcombine_u16(out4(vget_low_s16(xz.val[0]), vget_low_s16(xz.val[1])), out4(vget_high_s16(xz.val[0]), vget_high_s16(xz.val[1])));
				bytes[k] = vand_u8(vmovn_u16(out), weights);
			}
			const uint8x8_t sums = vpadd_u8(vpadd_u8(bytes[0], bytes[1]), vpadd_u8(bytes[2], bytes[3]));
			const uint32 out = vget_lane_u32(vreinterpret_u32_u8(vpadd_u8(sums, sums)), 0);
			const uint32 bits = model.triangles[i / 32] & ~(out | out << 1 | before >> 31 | out << 2 | before >> 30);
			before = out;
			seen[i / 32] = bits;
			any |= bits;
		}
	}
	return any != 0;
}

static uint32 GroundKey(const vu_state& s) { return (s.vi[2] & 0xFFFF) != 0; } // the second pass

static bool DrawGround(CGIF& gif, const vu_state& s, const HOST_MODEL& model, std::vector<uint32>& seen)
{
	enum { TEXTURED = 0x18, BLENDED = 0x48 }; // PRMODE, as the program sets it
	if(GroundKey(s) != model.key) return false;
	const bool any = SeenGround(s, model, seen);
	for(uint32 pass = 0; pass <= model.key; pass++)
	{
		gif.WriteMeshMode(pass ? BLENDED : TEXTURED);
		if(!any) continue;
		float32x4_t constants[MESH_CONSTANTS::COUNT];
		vu_ground_constants(&s, pass, constants);
		for(const auto& part : model.parts)
			gif.WriteMesh(part.count, seen.data() + part.first / 32, CGSHandler::GPU_MESH::LIT, *reinterpret_cast<const MESH_CONSTANTS*>(constants), static_cast<const MESH_VERTEX*>(part.vertices));
	}
	return true;
}

//--------------------------------------------------------------- models

enum { BOXES = std::size(g_meshPrograms) + 1, PEOPLE, FIRST_SCENE };

static uint32 Sum(const uint8* data, uint32 size, uint32x4_t h)
{
	const uint32x4_t prime = vdupq_n_u32(0x01000193);
	for(uint32 i = 0; i < size; i += 16) h = vmulq_u32(veorq_u32(h, vld1q_u32(reinterpret_cast<const uint32*>(data + i))), prime);
	uint32x2_t both = veor_u32(vget_low_u32(h), vshr_n_u32(vget_high_u32(h), 3));
	both = vmul_u32(both, vget_low_u32(prime));
	return vget_lane_u32(both, 0) ^ vget_lane_u32(vrev64_u32(both), 0) * 0x9E3779B1u;
}

uint32 HostModelNext(CVpu& vpu)
{
	if(!(g_hostMeshes & 1) || g_hostMeshPause) return 0;
	for(uint32 i = 0; i < std::size(g_meshPrograms); i++)
	{
		if(HostVu1IsNext(vpu, g_meshPrograms[i].start, g_meshPrograms[i].run)) return i + 1;
	}
	for(uint32 i = 0; i < ScenePrograms(); i++)
	{
		const auto first = SceneCode(i, 0), next = SceneCode(i, 1);
		if(HostVu1IsNext(vpu, first.entry, first.run) && HostVu1Has(vpu, next.entry, next.run)) return FIRST_SCENE + i;
	}
	if(g_hostBoxes && HostVu1IsNext(vpu, BOX_START, vu_auto_0018_d8207d92) && HostVu1Has(vpu, BOX_PROGRAM, vu_hand0298)) return BOXES;
	if(g_hostPeople && HostVu1IsNext(vpu, PEOPLE_START, vu_auto_1720_2c72fdef)) return PEOPLE;
	return 0;
}

bool HostModelIsScene(uint32 program) { return program >= FIRST_SCENE; }
bool HostModelIsBoxes(uint32 program) { return program == BOXES; }

uint32 HostModelSample(const uint8* start, uint32 size)
{
	__builtin_prefetch(start + 64);
	const uint8* middle = start + ((size / 2) & ~15u);
	__builtin_prefetch(middle);
	__builtin_prefetch(start + size - 32);
	alignas(16) static const uint32 first[4] = {0x811C9DC5, 0x811C9DC6, 0x811C9DC7, 0x811C9DC8};
	const uint32x4_t h = vld1q_u32(first);
	return Sum(start, std::min<uint32>(size, 96), h) ^ Sum(middle, 32, vaddq_u32(h, h)) ^ Sum(start + size - 32, 32, vmvnq_u32(h));
}

// Room for that many vertices at the end of the last area
static bool MakeRoom(STORE& store, CGIF& gif, uint32 room)
{
	if(!gif.CanMesh()) return false;
	return (store.last >= 0 && store.used + room <= AREA_VERTICES) || store.NewArea(gif, ~0u);
}

bool STORE::NewArea(CGIF& gif, uint32 before)
{
	int place = -1;
	for(uint32 i = 0; i < areas.size() && place < 0; i++) if(!areas[i].data) place = i;
	if(place < 0 && areas.size() < (g_hostMeshes == 3 ? 2 : g_hostMeshes == 5 ? 12 : MOST_AREAS))
	{
		static_assert(MOST_AREAS <= 1 << PLACE_BITS);
		place = areas.size(), areas.push_back({});
	}
	auto data = place >= 0 ? gif.TakeStoreArea() : nullptr;
	if(!data)
	{
		const uint32 list = g_hostListNumber.load(std::memory_order_relaxed);
		const auto value = [&](const AREA& a) { return list - a.list > 2 ? 0 : std::max(a.now, a.before); };
		int worst = -1;
		for(uint32 i = 0; i < areas.size(); i++)
		{
			const auto& a = areas[i];
			if(!a.data || a.number >> PLACE_BITS >= before) continue;
			if(worst < 0) { worst = i; continue; }
			const auto& w = areas[worst];
			const uint32 mine = value(a), other = value(w);
			if(mine != other ? mine < other : a.list != w.list ? a.list < w.list : a.number < w.number) worst = i;
		}
		if(worst < 0) return false;
		// What was drawn from it before stays as long as the GPU needs it
		gif.GiveStoreArea(areas[worst].data);
		areas[worst] = AREA();
		g_emptied++, g_hostStoresEmptied++;
		if(worst == last) last = -1;
		place = worst;
		data = gif.TakeStoreArea();
		if(!data) return false; // not yet
	}
	areas[place].data = data;
	areas[place].number = next++ << PLACE_BITS | place;
	areas[place].list = g_hostListNumber.load(std::memory_order_relaxed); // it is not the one to take back now
	areas[place].now = areas[place].before = 0;
	last = place, used = 0;
	return true;
}

bool HostModelStart(CVpu& vpu, HOST_MODEL& model, uint32 size)
{
	auto& store = g_stores[vpu.GetUnit()];
	const uint32 room = std::min<uint32>(size / (model.program == PEOPLE ? 14 : model.isScene ? SceneLeastVertex(model.program - FIRST_SCENE) : g_meshPrograms[model.program - 1].leastVertex), AREA_VERTICES);
	if(!MakeRoom(store, vpu.GetGif(), room)) return false;
	store.model = &model, store.good = true;
	store.out = store.End(), store.room = room, store.first = store.Number() >> STORE::PLACE_BITS;
	store.lowest = store.highest = 0;
	model.vertices = store.out, model.count = 0, model.store = store.Number();
	model.triangles.clear(), model.parts.clear(), model.places.clear();
	store.full = false;
	store.vpu = &vpu;
	if(model.program == PEOPLE)
	{
		g_modelScene[vpu.GetUnit()] = PEOPLE_SCENE;
		PeopleRecordStart(vpu.GetUnit(), model, reinterpret_cast<SCENE_VERTEX*>(store.out), room);
		return true;
	}
	if(model.isScene)
	{
		g_modelScene[vpu.GetUnit()] = model.program - FIRST_SCENE + 1;
		return SceneRecordStart(vpu.GetUnit(), model.program - FIRST_SCENE, model, HostVu1Registers(vpu), reinterpret_cast<SCENE_VERTEX*>(store.out), room);
	}
	const auto& program = g_meshPrograms[model.program - 1];
	model.key = program.ground ? GroundKey(HostVu1Registers(vpu)) : 0;
	g_modelProgram[vpu.GetUnit()] = program.run;
	return true;
}

static void SumParts(HOST_MODEL& model, const uint8* start, uint32 size)
{
	model.sums.clear();
	for(uint32 i = 0; i < size; i += PART) model.sums.push_back(Sum(start + i, std::min<uint32>(PART, size - i), vdupq_n_u32(i + 1)));
	model.nextSum = 0;
	g_made++, g_hostModelsMade++;
}

bool HostModelRead(CVpu& vpu, HOST_MODEL& model, const uint8* start, uint32 size)
{
	auto& store = g_stores[vpu.GetUnit()];
	auto& boxes = store.boxes;
	const bool read = BoxModelRead(model, start, size, boxes);
	const uint32 bytes = boxes.size() * sizeof(BOX_DATA), room = (bytes + sizeof(MESH_VERTEX) - 1) / sizeof(MESH_VERTEX);
	if(!read || room > AREA_VERTICES)
	{
		model.isRefused = true;
		if(g_refused++ < 3) HostLog("[VU1] a piece of %u bytes with boxes is not as expected", size);
		return false;
	}
	if(!MakeRoom(store, vpu.GetGif(), room)) return false;
	// What was in this place may have been the ground, in parts. Left there up to 0.54, this model seemed to be gone as soon as an area of
	// that ground was: made again 30000 times for each image, until the store had no area left. 3 images a second, for as long as it was seen.
	model.parts.clear(), model.places.clear(), model.triangles.clear();
	auto out = store.End();
	memcpy(static_cast<void*>(out), boxes.data(), bytes);
	store.used += (room + 1) & ~1u;
	model.vertices = out, model.count = boxes.size(), model.store = store.Number();
	SumParts(model, start, size);
	return true;
}

// The start runs as it is: it sends the state that the boxes are drawn with
static bool DrawBoxes(CVpu& vpu, const HOST_MODEL& model, std::vector<uint32>& codes)
{
	auto& gif = vpu.GetGif();
	auto& state = vpu.GetContext().m_State;
	const auto memory = reinterpret_cast<const uint32*>(vpu.GetVuMemory());
	if(memory[19 * 4] & 0x7FFF) return false; // sent at the start of each group: nothing
	if(!HostVu1Run(vpu, state, vpu.GetMicroMemory(), vpu.GetVuMemory(), BOX_START)) return false;
	if(!gif.CanMesh())
	{
		state.nPC = BOX_START; // the usual way, from there again
		return false;
	}
	auto& s = HostVu1Registers(vpu);
	const bool any = BoxModelLook(model, s, memory, codes);
	if(any)
	{
		MESH_CONSTANTS constants;
		memset(&constants, 0, sizeof(constants));
		BoxModelConstants(s, memory, reinterpret_cast<float32x4_t*>(&constants));
		for(const auto& group : model.groups)
		{
			const uint32 word = group.first / 8, words = (group.count + 7) / 8;
			uint32 shown = 0;
			for(uint32 i = 0; i < words; i++) shown |= codes[word + i];
			if(!shown) continue;
			gif.WriteMeshClamp(group.clamp);
			gif.WriteMesh(group.count, &codes[word], CGSHandler::GPU_MESH::BOXES, constants, reinterpret_cast<const MESH_VERTEX*>(static_cast<const BOX_DATA*>(model.vertices) + group.first));
		}
	}
	else codes.assign(model.count / 8, 0);
	gif.WriteMeshClamp(model.groups.back().clamp);
	BoxModelLeave(model, s, codes);
	g_boxModels++, g_boxes += model.count;
	return true;
}

bool HostModelEnd(CVpu& vpu, HOST_MODEL& model, const uint8* start, uint32 size)
{
	auto& store = g_stores[vpu.GetUnit()];
	store.model = nullptr;
	g_modelProgram[vpu.GetUnit()] = nullptr;
	g_modelScene[vpu.GetUnit()] = 0;
	if(model.isScene) store.good = store.good && SceneRecordEnd(vpu.GetUnit(), HostVu1Registers(vpu), vpu.GetContext().m_State.nPC);
	if(model.program == PEOPLE) store.good = store.good && PeopleRecordEnd(vpu.GetUnit());
	store.used += ((model.parts.empty() ? model.count : model.parts.back().count) + 1) & ~1u;
	if(store.full) return false;
	model.places.resize((model.places.size() + 63) & ~63u); // read by 32
	if(!store.good || !model.count || (store.highest > 32767 && store.lowest < 0))
	{
		if(g_hostMeshPause) return false; // it began meanwhile: nothing against this model
		// too wide for 16 bits, with a sign or not: another way next time
		if(!model.isShifted && store.lowest < 0 && store.highest > 32767 && store.lowest >= SHIFT - 32768 && store.highest <= SHIFT + 32767)
		{
			model.isShifted = true;
			return false;
		}
		model.isRefused = true;
		if(g_refused++ < 3) HostLog("[VU1] a model of %u bytes is not kept: %s, %u vertices of %u at most, positions %d to %d", size, store.good ? "whole" : "not whole", model.count, store.room, store.lowest, store.highest);
		return false;
	}
	model.isUnsigned = store.highest > 32767;
	auto& s = HostVu1Registers(vpu);
	memcpy(model.vi, &s.vi[1], sizeof(model.vi));
	if(!model.isScene && model.program != PEOPLE)
	{
		for(int i = 0; i < 3; i++) memcpy(model.vf[i], &s.vf[g_meshPrograms[model.program - 1].leaves[i].reg], 16);
	}
	memcpy(&model.i, &s.i, 4);
	model.pc = vpu.GetContext().m_State.nPC;
	SumParts(model, start, size);
	return true;
}

bool HostModelIsGone(CVpu& vpu, const HOST_MODEL& model)
{
	auto& store = g_stores[vpu.GetUnit()];
	if(!store.Has(model.store)) return true;
	for(const auto& part : model.parts) if(!store.Has(part.store)) return true;
	if(model.parts.empty()) store.Use(model.store, model.count);
	for(const auto& part : model.parts) store.Use(part.store, part.count);
	return false;
}

bool HostModelIsRight(CVpu& vpu, HOST_MODEL& model, const uint8* start, uint32 size)
{
	if(g_hostMeshes == 3 && !(g_drawn.fetch_add(1) % 13)) return g_changed++, false;
	const uint32 i = model.nextSum * PART;
	if(model.sums[model.nextSum] != Sum(start + i, std::min<uint32>(PART, size - i), vdupq_n_u32(i + 1))) return g_changed++, false;
	if(++model.nextSum == model.sums.size()) model.nextSum = 0;
	return true;
}

// As a whole, with the bones that the last piece brought. What the program would leave in its vector registers is not there: the
// one that follows starts again from the memory.
static bool DrawPeople(CVpu& vpu, const HOST_MODEL& model)
{
	auto& gif = vpu.GetGif();
	auto& s = HostVu1Registers(vpu);
	const auto memory = reinterpret_cast<const uint32*>(vpu.GetVuMemory());
	if(memory[19 * 4] & 0x7FFF) return false; // sent at the end of each group: nothing
	if(!PeopleAreInside(model, s, memory)) return g_peopleCut++, false;
	auto bones = gif.OpenMesh(CGSHandler::GPU_MESH::BONES);
	if(!bones) return false;
	const auto& last = model.batches.back();
	memcpy(static_cast<void*>(bones), memory + PEOPLE_BONE * 4, (last.first + 4) * 16);
	float32x4_t constants[MESH_CONSTANTS::COUNT];
	PeopleConstants(s, constants);
	gif.WriteMesh(model.count, model.triangles.data(), CGSHandler::GPU_MESH::PEOPLE, *reinterpret_cast<const MESH_CONSTANTS*>(constants), static_cast<const MESH_VERTEX*>(model.vertices));
	memcpy(&s.vi[1], model.vi, sizeof(model.vi)); // all that it changes
	memcpy(&s.i, &model.i, 4);
	s.clip = 0;
	g_people++;
	return true;
}

bool HostModelDraw(CVpu& vpu, HOST_MODEL& model)
{
	auto& gif = vpu.GetGif();
	if(!gif.CanMesh()) return false;
	if(model.program == BOXES)
	{
		if(!DrawBoxes(vpu, model, g_stores[vpu.GetUnit()].seen)) return false;
		vpu.GetContext().m_State.nPC = BOX_PROGRAM;
		g_drawn++;
		return true;
	}
	if(model.program == PEOPLE)
	{
		if(!DrawPeople(vpu, model)) return false;
		vpu.GetContext().m_State.nPC = model.pc;
		g_drawn++;
		return true;
	}
	auto& s = HostVu1Registers(vpu);
	if(model.isScene)
	{
		if(!SceneDraw(vpu.GetUnit(), model.program - FIRST_SCENE, s, reinterpret_cast<uint32*>(vpu.GetVuMemory()), model, g_stores[vpu.GetUnit()].seen)) return false;
		vpu.GetContext().m_State.nPC = model.pc;
		g_drawn++;
		return true;
	}
	const auto& program = g_meshPrograms[model.program - 1];
	if(program.ground)
	{
		if(!DrawGround(gif, s, model, g_stores[vpu.GetUnit()].seen)) return false;
	}
	else
	{
		float32x4_t constants[MESH_CONSTANTS::COUNT];
		program.constants(&s, reinterpret_cast<const uint32_t*>(vpu.GetVuMemory()), constants);
		if(model.isShifted) Shift(constants);
		gif.WriteMesh(model.count, model.triangles.data(), model.isUnsigned ? CGSHandler::GPU_MESH::LIT_UNSIGNED : CGSHandler::GPU_MESH::LIT, *reinterpret_cast<const MESH_CONSTANTS*>(constants), static_cast<const MESH_VERTEX*>(model.vertices));
	}
	memcpy(&s.vi[1], model.vi, program.integers * sizeof(model.vi[0]));
	for(int i = 0; i < 3; i++)
	{
		const auto& leaves = program.leaves[i];
		const uint32x4_t words = {1, 2, 4, 8}, mask = vtstq_u32(vdupq_n_u32(leaves.words), words);
		if(leaves.words) s.vf[leaves.reg] = vbslq_f32(mask, vreinterpretq_f32_u32(vld1q_u32(model.vf[i])), s.vf[leaves.reg]);
	}
	memcpy(&s.i, &model.i, 4);
	vpu.GetContext().m_State.nPC = model.pc;
	g_drawn++;
	return true;
}

//--------------------------------------------------------------- the buildings (vu1_building.cpp)

// In place of a run of program 0000a. They are known by the numbers that the game sends for each image, not by where these are.
// false: nothing was done
bool HostBuildingRun(CVpu& vpu, vu_state& s, uint32* memory)
{
	enum { SETS = 256, WAYS = 3 };
	static struct
	{
		std::vector<BUILDING> table;
		std::vector<BUILDING_VERTEX> out;
		uint32 use = 0;
	} units[2];
	if(!g_hostWalls || !(g_hostMeshes & 1) || g_hostMeshPause || vpu.GetVif().IsScanning() || (memory[19 * 4] & 0x7FFF)) return false;
	auto& gif = vpu.GetGif();
	if(!gif.CanMesh() || !gif.IsBetweenPackets()) return false;
	auto& unit = units[vpu.GetUnit()];
	auto& store = g_stores[vpu.GetUnit()];
	uint32 key[BUILDING::KEY], words;
	if(!BuildingKey(memory, key, words)) return false;
	if(unit.table.empty()) unit.table.resize(SETS * WAYS);
	uint32 h = 0x811C9DC5;
	for(uint32 i = 0; i < words; i++) h = (h ^ key[i]) * 0x01000193, h ^= h >> 15;
	auto ways = &unit.table[(h * 0x9E3779B1u >> 24) * WAYS], b = ways;
	static_assert(SETS == 256);
	bool known = false;
	for(uint32 i = 0; i < WAYS && !known; i++)
	{
		if(ways[i].words == words && !memcmp(ways[i].key, key, words * 4)) b = &ways[i], known = true;
		else if(ways[i].lastUse < b->lastUse) b = &ways[i];
	}
	b->lastUse = ++unit.use;
	if(!known || !store.Has(b->store))
	{
		b->words = 0;
		if(!BuildingRead(memory, *b, unit.out)) return false;
		const uint32 bytes = unit.out.size() * sizeof(BUILDING_VERTEX), room = (bytes + sizeof(MESH_VERTEX) - 1) / sizeof(MESH_VERTEX);
		if(!b->quads || room > AREA_VERTICES || store.model || !MakeRoom(store, gif, room)) return false;
		auto to = store.End();
		memcpy(static_cast<void*>(to), unit.out.data(), bytes);
		store.used += (room + 1) & ~1u;
		b->vertices = reinterpret_cast<const BUILDING_VERTEX*>(to), b->store = store.Number();
		memcpy(b->key, key, words * 4), b->words = words;
		g_buildingsMade++;
	}
	store.Use(b->store, b->quads * 6); // of 24 bytes
	const auto view = BuildingLook(memory, *b);
	if(view.near) return g_buildingsNear++, false;

	uint32 packet[4 * 6];
	SceneSendPacket(s, packet, BuildingFirstPacket(memory, packet));
	float32x4_t walls[SCENE_CONSTANTS], mirrors[SCENE_CONSTANTS];
	bool haveWalls = false, haveMirrors = false, sent = false;
	uint32 last[16];
	for(uint32 p = 0; p < b->parts; p++)
	{
		const auto& part = b->part[p];
		const uint32 hidden = view.hidden | (part.base ? memory[50 * 4 + 1] & 15 : 0);
		uint32 from = part.first, to = part.first + part.count;
		if(view.away) to = from;
		while(from < to && (hidden >> b->faces[from] & 1)) from++;
		while(to > from && (hidden >> b->faces[to - 1] & 1)) to--;
		if(from == to && p + 1 < b->parts) continue; // the program ends with the registers of the last one
		BuildingTexturePacket(memory, part.texture, packet);
		if(!sent || memcmp(last, packet + 4, sizeof(last))) SceneSendPacket(s, packet, 5);
		memcpy(last, packet + 4, sizeof(last)), sent = true;
		if(from == to) continue;
		uint32 triangles[BUILDING::MOST_QUADS / 8 + 1];
		const uint32 quads = to - from;
		memset(triangles, 0, (quads + 7) / 8 * 4);
		for(uint32 i = 0; i < quads; i++) triangles[i / 8] |= ((hidden >> b->faces[from + i] & 1) ? 0u : 0xCu) << (i % 8 * 4);
		auto& have = part.mirror ? haveMirrors : haveWalls;
		auto constants = part.mirror ? mirrors : walls;
		if(!have)
		{
			for(uint32 i = part.mirror ? MIRROR_CONSTANTS : BUILDING_CONSTANTS; i < SCENE_CONSTANTS; i++) constants[i] = vdupq_n_f32(0);
			part.mirror ? MirrorConstants(memory, constants) : BuildingConstants(memory, constants);
			have = true;
		}
		gif.WriteMesh(quads * 4, triangles, part.mirror ? CGSHandler::GPU_MESH::MIRROR : CGSHandler::GPU_MESH::BUILDING, *reinterpret_cast<const MESH_CONSTANTS*>(constants), reinterpret_cast<const MESH_VERTEX*>(b->vertices + from * 4));
	}
	BuildingLastPacket(memory, packet);
	SceneSendPacket(s, packet, 2);

	// what the program leaves: the height less the roof's, and its last addresses
	if((memory[47 * 4 + 1] & 4) && (memory[93 * 4 + 1] & 0x80))
	{
		float height;
		memcpy(&height, memory + 47 * 4, 4), height -= 1, memcpy(memory + 47 * 4, &height, 4);
	}
	memory[20 * 4 + 1] = 0x38C, memory[20 * 4 + 2] = 0x3D6, memory[20 * 4 + 3] = 0x3B1;
	s.vi[1] = 0x39B, s.vi[2] = static_cast<int16>(0x8001), s.vi[3] = 0x39D;
	s.clip = 0;
	g_buildings++;
	return true;
}
