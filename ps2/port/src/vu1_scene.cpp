// The fixed scenery by the GPU. Its objects are pieces of list that never change: a few batches of vertices, each drawn by a
// program of VU1 once or twice, three batches at a time, with packets that set the GS up in between. The programs differ in
// their details, not in their shape. So the program goes on as it is but for its loops over the vertices (its skeleton, made
// by ../../vu/vuskel.py): where one starts, the batch goes to the GPU, from the vertices kept the second time the object was seen.
//
// What the loops do besides, here: the triangles seen from behind are dropped, one plane each; so are those out of sight
// beyond the near or the far plane. The few that cross one of these are cut here, and sent as the polygons that remain.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include "vu1_scene.h"

extern "C"
{
uint32_t vu_skel0288(vu_state*, uint32_t*, uint32_t);
uint32_t vu_skel03a0(vu_state*, uint32_t*, uint32_t);
uint32_t vu_skel0328(vu_state*, uint32_t*, uint32_t);
uint32_t vu_skel0290(vu_state*, uint32_t*, uint32_t);
uint32_t vu_skel0308(vu_state*, uint32_t*, uint32_t);
uint32_t vu_skel1420(vu_state*, uint32_t*, uint32_t);
uint32_t vu_skel13b0(vu_state*, uint32_t*, uint32_t);
uint32_t vu_skel0380(vu_state*, uint32_t*, uint32_t);
uint32_t vu_skel0300(vu_state*, uint32_t*, uint32_t);
void vu_auto_0288_5a0258a7(vu_state*, uint32_t*, uint32_t);
void vu_auto_0308_2b867260(vu_state*, uint32_t*, uint32_t);
void vu_auto_0180_da7b5001(vu_state*, uint32_t*, uint32_t);
void vu_auto_03a0_a95c2586(vu_state*, uint32_t*, uint32_t);
void vu_auto_02a8_c3cd898d(vu_state*, uint32_t*, uint32_t);
void vu_auto_0328_835cf1ee(vu_state*, uint32_t*, uint32_t);
void vu_auto_00b8_e27e939f(vu_state*, uint32_t*, uint32_t);
void vu_auto_0290_d9dfb08c(vu_state*, uint32_t*, uint32_t);
void vu_auto_0180_3a622f5d(vu_state*, uint32_t*, uint32_t);
void vu_auto_0308_ac560c66(vu_state*, uint32_t*, uint32_t);
void vu_auto_11a8_8e54faaa(vu_state*, uint32_t*, uint32_t);
void vu_auto_1420_a8de079d(vu_state*, uint32_t*, uint32_t);
void vu_auto_0368_8a67f29f(vu_state*, uint32_t*, uint32_t);
void vu_auto_1120_cd6e4159(vu_state*, uint32_t*, uint32_t);
void vu_hand13b0(vu_state*, uint32_t*, uint32_t);
void vu_auto_0108_a4c80fe0(vu_state*, uint32_t*, uint32_t);
void vu_auto_0380_39b74a1b(vu_state*, uint32_t*, uint32_t);
void vu_auto_0140_cd7f9c6c(vu_state*, uint32_t*, uint32_t);
void vu_auto_0300_8e910ab7(vu_state*, uint32_t*, uint32_t);
}

enum
{
	CLIPS = 1,  // the program looks for what is out of its volume
	CULLS = 2,  // and for what is seen from behind
	MOST_CUTS = 512,
	MOST_BATCHES = 512, // of a model
	AREA = 4096,        // vertices: what one part of a model can have, at most
	FIRST_BATCH = 0x90,
	PACKET = 0x39B, // that sets the GS up
};
static inline float Lane(float32x4_t v, int i)
{
	float f[4];
	vst1q_f32(f, v);
	return f[i];
}
static inline float32x4_t Quad(float x, float y, float z, float w)
{
	const float f[4] = {x, y, z, w};
	return vld1q_f32(f);
}
static inline float32x4_t Integers(float32x4_t v) { return vcvtq_f32_u32(vandq_u32(vreinterpretq_u32_f32(v), vdupq_n_u32(0xFF))); }
static inline float32x4_t Memory(const uint32* mem, uint32 place) { return vld1q_f32(reinterpret_cast<const float*>(mem + place * 4)); }

//--------------------------------------------------------------- the constants, see GS_SCENE_VS
// m: the first of the four registers of the matrix. a, b: x, y and z of the screen are a * w + b * (x, y, z), or 0
static void Place(const vu_state& s, uint32 m, uint32 a, uint32 b, float32x4_t* k)
{
	for(uint32 j = 0; j < 4; j++) k[2 + j] = a ? vmlaq_n_f32(vmulq_f32(s.vf[m + j], s.vf[b]), s.vf[a], Lane(s.vf[m + j], 3)) : s.vf[m + j];
	k[12] = Quad(0, 0, 1, 0);
}

static void Constants03a0(const vu_state& s, const uint32*, const HOST_MODEL& model, uint32 pass, float32x4_t* k)
{
	if(!pass)
	{
		k[0] = Quad(0.02f, 0.01f, 0, Lane(s.vf[8], 0) * 16);
		k[1] = Quad(Lane(s.vf[10], 0), Lane(s.vf[10], 1), 0, 255);
		Place(s, 13, 12, 11, k);
		k[13] = vsetq_lane_f32(0, s.vf[9], 3);
		k[14] = Quad(0, 0, 0, floorf(model.alpha * Lane(s.vf[9], 3)));
		return;
	}
	// what is around, seen in it
	k[0] = vsetq_lane_f32(1.0f / 124, vsetq_lane_f32(0, k[0], 1), 2);
	k[1] = Quad(0.5f, 0.5f, 0.5f, 255);
	k[12] = s.vf[6];
	for(uint32 j = 0; j < 3; j++) k[9 + j] = s.vf[3 + j];
	k[13] = vdupq_n_f32(0);
	k[14] = Integers(s.vf[17]);
}

static void Constants0328(const vu_state& s, const uint32*, const HOST_MODEL& model, uint32, float32x4_t* k)
{
	k[0] = Quad(Lane(s.vf[8], 3), Lane(s.vf[9], 3), 0, Lane(s.vf[7], 0) * 16);
	k[1] = Quad(0, 0, 0, Lane(s.vf[5], 3));
	Place(s, 14, 13, 12, k);
	k[13] = vsetq_lane_f32(0, s.vf[10], 3);
	k[14] = Quad(0, 0, 0, Lane(Integers(s.vf[11]), 3));
}

static void Constants0290(const vu_state& s, const uint32*, const HOST_MODEL& model, uint32, float32x4_t* k)
{
	k[0] = Quad(0.05f, 0.05f, 0, 16);
	k[1] = Quad(0, 0, 0, 255);
	Place(s, 4, 3, 2, k);
	k[13] = vsetq_lane_f32(1, s.vf[8], 3);
}

static void Constants0308(const vu_state& s, const uint32*, const HOST_MODEL& model, uint32, float32x4_t* k)
{
	k[0] = Quad(0.01f, 0.01f, 0, Lane(s.vf[5], 0) * 16);
	k[1] = Quad(Lane(s.vf[3], 0), Lane(s.vf[3], 1), 0, 255);
	Place(s, 9, 8, 7, k);
	k[13] = s.vf[4];
}

static void Constants0288(const vu_state& s, const uint32* mem, const HOST_MODEL& model, uint32, float32x4_t* k)
{
	// one colour, and the light that comes back from above
	const float32x4_t color = vmulq_n_f32(Memory(mem, 46), 128);
	const float shine = Lane(s.vf[4], 1) * 128;
	k[0] = Quad(0.01f, 0.05f, 0, 16);
	k[1] = Quad(0, 0, 0, 255);
	Place(s, 5, 0, 0, k);
	k[9] = Quad(1, 0, 0, 0), k[10] = Quad(0, 1, 0, 0), k[11] = Quad(0, 0, 1, 0);
	k[12] = vsetq_lane_f32(0, vnegq_f32(s.vf[9]), 3);
	k[13] = vsetq_lane_f32(Lane(Integers(s.vf[3]), 3), color, 3);
	k[16] = Quad(shine, shine, shine, 0);
}

static void Constants1420(const vu_state& s, const uint32*, const HOST_MODEL& model, uint32, float32x4_t* k)
{
	k[0] = Quad(0.02f, 0.01f, 0, Lane(s.vf[10], 2) * 16);
	k[1] = Quad(Lane(s.vf[8], 0), Lane(s.vf[8], 1), 0, 255);
	Place(s, 4, 0, 0, k);
	k[13] = vsetq_lane_f32(Lane(s.vf[9], 3) * Lane(s.vf[11], 3), s.vf[9], 3);
}

static void Constants13b0(const vu_state& s, const uint32* mem, const HOST_MODEL& model, uint32 pass, float32x4_t* k)
{
	if(!pass)
	{
		k[0] = Quad(0.02f, 0.005f, 0, 16);
		k[1] = Quad(0, 0, 0, 255);
		Place(s, 2, 0, 0, k);
		k[14] = Integers(s.vf[10]);
		return;
	}
	// the texture from the place
	k[0] = vsetq_lane_f32(0, k[0], 1);
	for(uint32 j = 0; j < 3; j++) k[6 + j] = Memory(mem, 52 + j);
	k[1] = vcombine_f32(vget_low_f32(Memory(mem, 55)), vget_high_f32(k[1]));
}

// Inside of the closed places: the colours are in the list
static void Constants0380(const vu_state& s, const uint32*, const HOST_MODEL&, uint32, float32x4_t* k)
{
	k[0] = Quad(0.02f, 0.01f, 0, Lane(s.vf[7], 2) * 16);
	k[1] = Quad(0, 0, 0, 255);
	Place(s, 3, 0, 0, k);
	k[13] = vdupq_n_f32(1);
}

static void Constants0300(const vu_state& s, const uint32*, const HOST_MODEL&, uint32 pass, float32x4_t* k)
{
	if(!pass)
	{
		k[0] = Quad(0.01f, 0.01f, 0, 16);
		k[1] = Quad(0, 0, 0, 255);
		Place(s, 4, 0, 0, k);
		k[13] = vdupq_n_f32(1);
		return;
	}
	// the light, a texture over the first one
	k[13] = vdupq_n_f32(0);
	k[14] = Integers(s.vf[12]);
}

//--------------------------------------------------------------- the volume where nothing has to be cut
// Of the programs that find it from the place on the screen: (the place - vf[from]) * vf[from + 1]. m: the matrix to it
static void VolumeOfScreen(const vu_state& s, uint32 matrix, float deep, uint32 from, float32x4_t* m)
{
	const float32x4_t scale = vsetq_lane_f32(1, s.vf[from + 1], 3), shift = vsetq_lane_f32(0, s.vf[from], 3);
	const float32x4_t depth = Quad(1, 1, deep, 1);
	for(uint32 j = 0; j < 4; j++) m[j] = vmulq_f32(vmlsq_n_f32(vmulq_f32(s.vf[matrix + j], depth), shift, Lane(s.vf[matrix + j], 3)), scale);
}
static void Volume0380(const vu_state& s, float32x4_t* m) { VolumeOfScreen(s, 3, Lane(s.vf[7], 2), 8, m); }
static void Volume1420(const vu_state& s, float32x4_t* m) { VolumeOfScreen(s, 4, Lane(s.vf[10], 2), 13, m); }

//--------------------------------------------------------------- the programs
struct HEAD
{
	uint16 at, after;
	uint8 ring, base; // the vector register that has the batches' addresses, the integer one that gets that of this batch
	uint8 pass;
};
static const struct PROGRAM
{
	uint16 start;
	uint32_t (*skeleton)(vu_state*, uint32_t*, uint32_t);
	SCENE_CODE code[2];
	HEAD heads[3];
	uint8 stride;            // quadwords for the place of a vertex
	bool texture, color;     // where they are: with the place, or in the packet
	bool normal;             // it is needed
	bool plain;              // the program makes the colours, from nothing in the list
	uint8 volume, eye;       // registers: matrix to the volume where nothing has to be cut, place of the eye
	uint8 leastVertex;       // bytes in the list
	uint32 (*how)(const vu_state&, const uint32* mem);
	void (*constants)(const vu_state&, const uint32* mem, const HOST_MODEL&, uint32 pass, float32x4_t* k);
	void (*findVolume)(const vu_state&, float32x4_t* m) = nullptr; // instead of the registers of volume
	bool second = false;     // the second pass has a texture of its own, after each place: its vertices follow the first ones
} g_scenes[] = {
    {0x0180, vu_skel03a0, {{0x0180, vu_auto_0180_da7b5001}, {0x03A0, vu_auto_03a0_a95c2586}}, {{0x03F8, 0x08D0, 17, 4, 0}, {0x0B08, 0x1008, 27, 1, 1}}, 2, false, false, true, false, 13, 7, 10,
     [](const vu_state&, const uint32* mem) -> uint32 { return CLIPS | ((mem[51 * 4 + 1] & 0xFFFF) ? CULLS : 0); }, Constants03a0},
    {0x02A8, vu_skel0328, {{0x02A8, vu_auto_02a8_c3cd898d}, {0x0328, vu_auto_0328_835cf1ee}}, {{0x0358, 0x07C0, 2, 5, 0}}, 2, false, true, false, false, 14, 0, 10,
     [](const vu_state&, const uint32*) -> uint32 { return CLIPS; }, Constants0328},
    {0x00B8, vu_skel0290, {{0x00B8, vu_auto_00b8_e27e939f}, {0x0290, vu_auto_0290_d9dfb08c}}, {{0x02E8, 0x0728, 9, 5, 0}}, 2, false, true, false, false, 4, 0, 10,
     [](const vu_state&, const uint32*) -> uint32 { return CLIPS; }, Constants0290},
    {0x0180, vu_skel0308, {{0x0180, vu_auto_0180_3a622f5d}, {0x0308, vu_auto_0308_ac560c66}}, {{0x0338, 0x08B8, 13, 6, 0}}, 2, false, false, false, false, 9, 6, 10,
     [](const vu_state& s, const uint32*) -> uint32 { return s.vi[2] & (CLIPS | CULLS); }, Constants0308},
    {0x11A8, vu_skel1420, {{0x11A8, vu_auto_11a8_8e54faaa}, {0x1420, vu_auto_1420_a8de079d}}, {{0x1450, 0x2140, 15, 7, 0}}, 1, false, false, false, false, 4, 12, 10,
     [](const vu_state& s, const uint32*) -> uint32 { return s.vi[3] & (CLIPS | CULLS); }, Constants1420, Volume1420},
    {0x0368, vu_skel13b0, {{0x0368, vu_auto_0368_8a67f29f}, {0x13B0, vu_hand13b0}}, {{0x0418, 0x0F28, 11, 5, 0}, {0x1408, 0x1F18, 11, 4, 0}, {0x2138, 0x2B48, 11, 5, 1}}, 2, true, false, false, false, 6, 0, 10,
     [](const vu_state&, const uint32* mem) -> uint32 { return (mem[49 * 4] & 0xFFFF) ? CLIPS : 0; }, Constants13b0},
    {0x1120, vu_skel13b0, {{0x1120, vu_auto_1120_cd6e4159}, {0x13B0, vu_hand13b0}}, {{0x0418, 0x0F28, 11, 5, 0}, {0x1408, 0x1F18, 11, 4, 0}, {0x2138, 0x2B48, 11, 5, 1}}, 2, true, false, false, false, 6, 0, 10,
     [](const vu_state&, const uint32* mem) -> uint32 { return (mem[49 * 4] & 0xFFFF) ? CLIPS : 0; }, Constants13b0},
    {0x0288, vu_skel0288, {{0x0288, vu_auto_0288_5a0258a7}, {0x0308, vu_auto_0308_2b867260}}, {{0x0338, 0x08D8, 14, 6, 0}}, 1, false, false, false, true, 10, 9, 10,
     [](const vu_state& s, const uint32*) -> uint32 { return s.vi[2] ? CLIPS : 0; }, Constants0288},
    {0x0108, vu_skel0380, {{0x0108, vu_auto_0108_a4c80fe0}, {0x0380, vu_auto_0380_39b74a1b}}, {{0x03B0, 0x0EF8, 10, 7, 0}}, 1, false, false, false, false, 0, 0, 10,
     [](const vu_state& s, const uint32*) -> uint32 { return s.vi[3] & CLIPS; }, Constants0380, Volume0380},
    {0x0140, vu_skel0300, {{0x0140, vu_auto_0140_cd7f9c6c}, {0x0300, vu_auto_0300_8e910ab7}}, {{0x0358, 0x0E50, 12, 6, 0}, {0x1078, 0x19F0, 13, 6, 1}}, 2, false, false, false, false, 8, 0, 7,
     [](const vu_state& s, const uint32*) -> uint32 { return s.vi[2] ? CLIPS : 0; }, Constants0300, nullptr, true},
};

unsigned ScenePrograms() { return sizeof(g_scenes) / sizeof(g_scenes[0]); }
uint16 SceneStart(unsigned program) { return g_scenes[program].start; }
SCENE_CODE SceneCode(unsigned program, unsigned part) { return part < 2 ? g_scenes[program].code[part] : SCENE_CODE{0, nullptr}; }
unsigned SceneLeastVertex(unsigned program) { return g_scenes[program].leastVertex; }

static const HEAD& FindHead(const PROGRAM& program, uint32 at)
{
	for(const auto& head : program.heads)
		if(head.at == at) return head;
	return program.heads[0]; // never
}

static uint32 BatchAddress(const vu_state& s, const HEAD& head) { return vgetq_lane_u32(vreinterpretq_u32_f32(s.vf[head.ring]), 0) & 0x3FF; }
// What the program does with the addresses around its loop
static void TurnRing(vu_state& s, const HEAD& head, uint32 address)
{
	s.vf[head.ring] = vextq_f32(s.vf[head.ring], s.vf[head.ring], 1);
	s.vi[head.base] = address;
}

//--------------------------------------------------------------- drawing
static struct DRAWING
{
	bool sends = false;
	const HOST_MODEL* model = nullptr;
	const std::vector<uint32>* seen = nullptr;
	bool second = false; // the second pass has its own vertices
	float32x4_t constants[2][SCENE_CONSTANTS];
	uint32 pass = 0, first = 0, last = 0; // vertices to be sent
	uint32 cuts = 0;            // triangles to be cut, by their last vertex, in order
	uint16 cut[MOST_CUTS];
	bool clips = false;
	float planes[6][4]; // when it clips: what is below 0 for one of them is out
} g_drawings[SCENE_UNITS + 1]; // the last one only keeps models

// Those of the second pass, when it has its own, are after the others of the same part
static const SCENE_VERTEX* VerticesAt(const DRAWING& d, uint32 at)
{
	const auto& parts = d.model->parts;
	uint32 number = parts.size(), end = d.model->triangles.size() * 32;
	auto vertices = static_cast<const SCENE_VERTEX*>(d.model->vertices);
	uint32 first = 0;
	while(number)
	{
		first = parts[--number].first, vertices = static_cast<const SCENE_VERTEX*>(parts[number].vertices);
		if(first <= at) break;
		end = first;
	}
	return vertices + (at - first) + (d.second && d.pass ? end - first : 0);
}

// What is left of a triangle inside of the volume, sent as a fan
static void SendCut(vu_state& s, const DRAWING& d, uint32 last)
{
	SCENE_VERTEX from[3];
	memcpy(from, VerticesAt(d, last - 2), sizeof(from)); // slow to read: once
	CORNER corners[2][10];
	uint32 count = 3, now = 0;
	for(int i = 0; i < 3; i++) corners[0][i] = Corner(from[i]);
	if(!d.pass || !d.second)
	{
		const auto& all = d.model->farSt;
		auto it = std::lower_bound(all.begin(), all.end(), last - 2, [](const HOST_MODEL::FAR_ST& a, uint32 vertex) { return a.vertex < vertex; });
		for(; it != all.end() && it->vertex <= last; it++) for(int a = 0; a < 2; a++) corners[0][it->vertex + 2 - last].st[a] = it->st[a];
	}
	for(int p = 0; p < (d.clips ? 6 : 0); p++)
	{
		const auto& plane = d.planes[p];
		const auto above = [&plane](const CORNER& c) { return plane[0] * c.place[0] + plane[1] * c.place[1] + plane[2] * c.place[2] + plane[3]; };
		const auto in = corners[now];
		auto out = corners[now ^ 1];
		uint32 left = 0;
		for(uint32 i = 0; i < count; i++)
		{
			const auto &a = in[i], &b = in[i + 1 == count ? 0 : i + 1];
			const float da = above(a), db = above(b);
			if(da >= 0) out[left++] = a;
			if((da >= 0) == (db >= 0)) continue;
			// always from the same end, so that its neighbour is cut at the same place
			const bool swap = da < 0;
			const float *x = swap ? b.place : a.place, *y = swap ? a.place : b.place, dx = swap ? db : da, dy = swap ? da : db, at = dx / (dx - dy);
			float* o = out[left++].place;
			for(uint32 j = 0; j < sizeof(CORNER) / 4; j++) o[j] = x[j] + (y[j] - x[j]) * at;
		}
		count = left, now ^= 1;
		if(count < 3) return;
	}
	uint32 packet[4 + 10 * 12] = {0x8000 | count, 0x3002C000, 0x512, 0};
	for(uint32 i = 0; i < count; i++)
	{
		const auto o = PointAt(corners[now][i], reinterpret_cast<const float(*)[4]>(d.constants[d.pass]));
		uint32* to = packet + 4 + i * 12;
		const float stq[3] = {o.stq[0] * o.stq[2], o.stq[1] * o.stq[2], o.stq[2]};
		memcpy(to, stq, sizeof(stq));
		for(int a = 0; a < 4; a++) to[4 + a] = static_cast<uint32>(o.color[a]);
		for(int a = 0; a < 3; a++) to[8 + a] = static_cast<uint32>(std::max(static_cast<int32>(o.place[a]), 0));
	}
	SceneSendPacket(s, packet, 1 + count * 3);
}

static void SendBatches(vu_state& s, DRAWING& d)
{
	if(d.first == d.last) return;
	// from a multiple of 32, for the bits
	const uint32 base = d.first & ~31u, count = d.last - base, words = (count + 31) / 32;
	uint32 triangles[4096 / 32 + 1], any = 0;
	for(uint32 i = 0; i < words; i++) triangles[i] = (*d.seen)[base / 32 + i];
	triangles[0] &= ~0u << (d.first & 31);
	if(count & 31) triangles[words - 1] &= (1u << (count & 31)) - 1;
	for(uint32 i = 0; i < words; i++) any |= triangles[i];
	if(any) SceneSendMesh(s, count, triangles, d.constants[d.pass], VerticesAt(d, base));
	for(uint32 i = 0; i < d.cuts; i++)
		if(d.cut[i] >= d.first && d.cut[i] < d.last) SendCut(s, d, d.cut[i]);
	d.first = d.last;
}

extern "C" void vu_skel_kick(vu_state* s, uint32_t* mem, uint32_t address)
{
	auto& d = g_drawings[s->kicks[0]];
	address &= 0x3FF;
	if(!d.sends || (address >= FIRST_BATCH && address < PACKET) || !(mem[address * 4] & 0x7FFF)) return; // a batch, or an empty packet
	SendBatches(*s, d);
	SceneSendState(*s, address);
}

// One bit for each of 32 triangles that the eye sees from the front
static inline uint32 Facing(const float* planes, float32x4_t eye)
{
	uint8x8_t bytes[4];
	for(int k = 0; k < 4; k++, planes += 32)
	{
		__builtin_prefetch(planes + 64), __builtin_prefetch(planes + 72), __builtin_prefetch(planes + 80), __builtin_prefetch(planes + 88);
		float32x4_t a = vld1q_f32(planes + 12), b = vld1q_f32(planes + 28);
		a = vmlaq_lane_f32(a, vld1q_f32(planes), vget_low_f32(eye), 0), b = vmlaq_lane_f32(b, vld1q_f32(planes + 16), vget_low_f32(eye), 0);
		a = vmlaq_lane_f32(a, vld1q_f32(planes + 4), vget_low_f32(eye), 1), b = vmlaq_lane_f32(b, vld1q_f32(planes + 20), vget_low_f32(eye), 1);
		a = vmlaq_lane_f32(a, vld1q_f32(planes + 8), vget_high_f32(eye), 0), b = vmlaq_lane_f32(b, vld1q_f32(planes + 24), vget_high_f32(eye), 0);
		const uint16x8_t behind = vcombine_u16(vmovn_u32(vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(a), 31))), vmovn_u32(vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(b), 31))));
		bytes[k] = vbic_u8(vcreate_u8(0x8040201008040201ULL), vmovn_u16(behind));
	}
	const uint8x8_t sums = vpadd_u8(vpadd_u8(bytes[0], bytes[1]), vpadd_u8(bytes[2], bytes[3]));
	return vget_lane_u32(vreinterpret_u32_u8(vpadd_u8(sums, sums)), 0);
}

static inline uint32 Range(uint32 word, uint32 first, uint32 last) // the bits of a word that are of the vertices first to last - 1
{
	const uint32 base = word * 32;
	uint32 bits = ~0u;
	if(first > base) bits &= ~0u << (first - base);
	if(last < base + 32) bits &= (1u << (last - base)) - 1;
	return bits;
}

// The triangles that are to be drawn, and those that have to be cut before. false: all to the program
static bool Look(const PROGRAM& program, const vu_state& s, const uint32* mem, const HOST_MODEL& model, float scale, std::vector<uint32>& seen, DRAWING& d)
{
	const uint32 how = program.how(s, mem);
	seen = model.triangles;
	uint16 crossing[MOST_BATCHES];
	uint32 crossings = 0;
	float32x4_t m[4], plus[4], minus[4]; // to the volume: w + x, w + y, w + z, and w - x...: not below 0 inside
	if(how & CLIPS)
	{
		if(program.findVolume) program.findVolume(s, m);
		else for(uint32 j = 0; j < 4; j++) m[j] = s.vf[program.volume + j];
		for(uint32 j = 0; j < 3; j++) m[j] = vmulq_n_f32(m[j], scale), m[3] = vmlaq_n_f32(m[3], m[j], model.origin[j]);
		for(uint32 j = 0; j < 4; j++)
		{
			const float32x4_t w = vdupq_lane_f32(vget_high_f32(m[j]), 1);
			plus[j] = vaddq_f32(w, m[j]), minus[j] = vsubq_f32(w, m[j]);
		}
		for(uint32 i = 0; i < model.batches.size(); i++)
		{
			const auto& batch = model.batches[i];
			const float32x4_t c = vld1q_f32(batch.center), h = vld1q_f32(batch.half);
			const auto at = [&](const float32x4_t* p) __attribute__((always_inline)) { return vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(p[3], p[0], vget_low_f32(c), 0), p[1], vget_low_f32(c), 1), p[2], vget_high_f32(c), 0); };
			const auto around = [&](const float32x4_t* p) __attribute__((always_inline)) { return vmlaq_lane_f32(vmlaq_lane_f32(vmulq_lane_f32(vabsq_f32(p[0]), vget_low_f32(h), 0), vabsq_f32(p[1]), vget_low_f32(h), 1), vabsq_f32(p[2]), vget_high_f32(h), 0); };
			const float32x4_t a = at(plus), b = at(minus), ra = around(plus), rb = around(minus);
			// all of it beyond a plane? all of it between the near and the far one?
			const uint32x4_t beyond = vorrq_u32(vreinterpretq_u32_f32(vaddq_f32(a, ra)), vreinterpretq_u32_f32(vaddq_f32(b, rb)));
			const uint32x4_t outside = vorrq_u32(vreinterpretq_u32_f32(vsubq_f32(a, ra)), vreinterpretq_u32_f32(vsubq_f32(b, rb)));
			uint32 words[4], words2[4];
			vst1q_u32(words, beyond), vst1q_u32(words2, outside);
			if((words[0] | words[1] | words[2]) >> 31)
			{
				for(uint32 w = batch.first / 32; w * 32 < batch.first + batch.count; w++) seen[w] &= ~Range(w, batch.first, batch.first + batch.count);
			}
			else if(words2[2] >> 31) crossing[crossings++] = i;
		}
	}
	if(how & CULLS)
	{
		const float32x4_t eye = vsubq_f32(vmulq_n_f32(s.vf[program.eye], 1 / scale), vld1q_f32(model.origin));
		for(uint32 w = 0; w < seen.size(); w++)
			if(seen[w]) seen[w] &= Facing(model.planes.data() + w * 128, eye);
	}
	for(uint32 i = 0; i < crossings; i++)
	{
		const auto& batch = model.batches[crossing[i]];
		uint8 codes[3] = {}; // the planes that the last three vertices are beyond: near and far, then the sides
		const int16* place = model.places.data() + batch.first * 4;
		for(uint32 v = batch.first; v < batch.first + batch.count; v++, place += 4)
		{
			const float32x4_t p = vcvtq_f32_s32(vmovl_s16(vld1_s16(place)));
			const auto at = [&](const float32x4_t* q) __attribute__((always_inline)) { return vmlaq_lane_f32(vmlaq_lane_f32(vmlaq_lane_f32(q[3], q[0], vget_low_f32(p), 0), q[1], vget_low_f32(p), 1), q[2], vget_high_f32(p), 0); };
			static const int32 shifts[2][4] = {{-29, -28, -31, -32}, {-27, -26, -30, -32}}; // z: 1 and 2, x: 4 and 16, y: 8 and 32
			const uint32x4_t a = vshlq_u32(vandq_u32(vreinterpretq_u32_f32(at(plus)), vdupq_n_u32(0x80000000)), vld1q_s32(shifts[0]));
			const uint32x4_t b = vshlq_u32(vandq_u32(vreinterpretq_u32_f32(at(minus)), vdupq_n_u32(0x80000000)), vld1q_s32(shifts[1]));
			const uint32x4_t c = vorrq_u32(a, b);
			const uint32x2_t c2 = vorr_u32(vget_low_u32(c), vget_high_u32(c));
			codes[0] = codes[1], codes[1] = codes[2];
			codes[2] = vget_lane_u32(vorr_u32(c2, vrev64_u32(c2)), 0);
			uint32& bits = seen[v / 32];
			if(!(bits >> (v % 32) & 1) || !((codes[0] | codes[1] | codes[2]) & 3)) continue;
			bits &= ~(1u << (v % 32));
			if(codes[0] & codes[1] & codes[2]) continue;
			if(d.cuts == MOST_CUTS) return false;
			d.cut[d.cuts++] = v;
		}
	}
	for(const uint32 v : model.farTriangles)
	{
		if(!(seen[v / 32] >> (v % 32) & 1)) continue;
		seen[v / 32] &= ~(1u << (v % 32));
		if(d.cuts == MOST_CUTS) return false;
		d.cut[d.cuts++] = v;
	}
	d.clips = how & CLIPS;
	if(d.cuts && d.clips)
	{
		float at[2][4][4];
		for(int j = 0; j < 4; j++) vst1q_f32(at[0][j], minus[j]), vst1q_f32(at[1][j], plus[j]);
		static const uint8 axes[3] = {2, 0, 1}; // the near and the far one first: what is behind has gone then
		for(int p = 0; p < 6; p++)
			for(int j = 0; j < 4; j++) d.planes[p][j] = at[p & 1][j][axes[p / 2]];
	}
	return true;
}

bool SceneDraw(unsigned unit, unsigned number, vu_state& s, uint32* mem, HOST_MODEL& model, std::vector<uint32>& seen)
{
	const auto& program = g_scenes[number];
	auto& d = g_drawings[unit];
	alignas(16) uint8 before[offsetof(vu_state, kicks)];
	memcpy(before, &s, sizeof(before));
	s.kicks[0] = unit;
	d.sends = true, d.model = &model, d.seen = &seen;
	d.first = d.last = d.pass = d.cuts = 0;
	d.second = program.second;
	uint32 pc = program.start, turn = 0, known = 0;
	for(uint32 run = 0; run < model.runs; run++)
	{
		uint32 next = program.skeleton(&s, mem, pc);
		while(next & 1)
		{
			const auto& head = FindHead(program, next & ~1u);
			if(!(known >> head.pass & 1))
			{
				// the registers have all that the program works with, and nothing was drawn yet
				auto k = d.constants[head.pass];
				if(head.pass) memcpy(k, d.constants[0], sizeof(d.constants[0]));
				else
				{
					for(uint32 i = 0; i < SCENE_CONSTANTS; i++) k[i] = vdupq_n_f32(0);
					// added by the GPU, whole numbers: a place that two models share is the same for both to the last bit
					k[15] = vld1q_f32(model.origin);
				}
				program.constants(s, mem, model, head.pass, k);
				if(!known && !Look(program, s, mem, model, Lane(k[0], 0), seen, d))
				{
					memcpy(&s, before, sizeof(before));
					d.sends = false;
					return false;
				}
				known |= 1 << head.pass;
			}
			const auto& batch = model.batches[model.order[turn++]];
			if(d.first == d.last || d.pass != head.pass || d.last != batch.first)
			{
				SendBatches(s, d);
				d.first = batch.first, d.pass = head.pass;
			}
			d.last = batch.first + batch.count;
			TurnRing(s, head, BatchAddress(s, head));
			next = program.skeleton(&s, mem, head.after);
		}
		pc = next;
	}
	SendBatches(s, d);
	d.sends = false;
	for(const auto& left : model.left) s.vf[left.reg] = vbslq_f32(vld1q_u32(left.mask), vreinterpretq_f32_u32(vld1q_u32(left.value)), s.vf[left.reg]);
	memcpy(&s.vi[1], &model.leftInteger[1], 15 * sizeof(s.vi[0]));
	return true;
}

//--------------------------------------------------------------- keeping
struct RAW
{
	int32 position[3], st[2], second[2];
	uint32 color[4], normal[3], flags;
};
static struct RECORD
{
	vu_state s;
	alignas(16) uint32 mem[0x1000];
	const PROGRAM* program;
	HOST_MODEL* model;
	SCENE_VERTEX* out;
	uint32 room, pc;
	bool good;
	int16 batchAt[0x400];
	std::vector<RAW> raw;
} g_records[SCENE_UNITS];

bool SceneRecordStart(unsigned unit, unsigned number, HOST_MODEL& model, const vu_state& s, SCENE_VERTEX* out, uint32 room)
{
	auto& r = g_records[unit];
	r.s = s;
	r.s.kicks[0] = SCENE_UNITS; // sends nothing
	r.program = &g_scenes[number], r.model = &model, r.out = out, r.room = room;
	r.pc = r.program->start, r.good = true;
	r.raw.clear();
	memset(r.batchAt, 0xFF, sizeof(r.batchAt));
	model.batches.clear(), model.order.clear(), model.planes.clear(), model.places.clear(), model.triangles.clear(), model.left.clear();
	model.farSt.clear(), model.farTriangles.clear();
	model.runs = 0;
	return true;
}

static uint32 g_sceneArea = AREA; // less, to test
static bool RecordBatch(RECORD& r, uint32 b)
{
	auto& model = *r.model;
	const auto& program = *r.program;
	const uint32 count = r.mem[b * 4] & 0x7FFF, p = b + 1 + (r.mem[4 + 1] & 0xFFFF);
	if(b < FIRST_BATCH || count < 3 || b + 1 + 3 * count > PACKET || p < b || p + program.stride * count > PACKET || model.batches.size() == MOST_BATCHES || r.raw.size() + count > 4 * AREA) return false;
	r.batchAt[b] = model.batches.size();
	model.batches.push_back({static_cast<uint32>(r.raw.size()), count, {}, {}});
	for(uint32 i = 0; i < count; i++)
	{
		const uint32 *packet = r.mem + (b + 1 + 3 * i) * 4, *place = r.mem + (p + program.stride * i) * 4;
		RAW raw = {};
		memcpy(raw.position, place, 12);
		memcpy(raw.st, program.texture ? place + 4 : packet, 8);
		memcpy(raw.color, program.color ? place + 4 : packet + 4, 16);
		if(program.normal) memcpy(raw.normal, place + 4, 12);
		if(program.second) memcpy(raw.second, place + 4, 8);
		if(program.plain) std::fill_n(raw.color, 4, 1);
		raw.flags = packet[11];
		r.raw.push_back(raw);
	}
	return true;
}

void SceneRecordRun(unsigned unit, const uint32* memory)
{
	auto& r = g_records[unit];
	if(!r.good) return;
	r.good = false; // until it is through
	memcpy(r.mem, memory, sizeof(r.mem));
	uint32 next = r.program->skeleton(&r.s, r.mem, r.pc);
	while(next & 1)
	{
		const auto& head = FindHead(*r.program, next & ~1u);
		const uint32 b = BatchAddress(r.s, head);
		if(!head.pass && !RecordBatch(r, b)) return;
		if(r.batchAt[b] < 0 || r.model->order.size() > 2000) return;
		r.model->order.push_back(r.batchAt[b]);
		TurnRing(r.s, head, b);
		next = r.program->skeleton(&r.s, r.mem, head.after);
	}
	r.pc = next;
	r.model->runs++;
	r.good = true;
}

bool SceneRecordEnd(unsigned unit, const vu_state& s, uint32 pc)
{
	auto& r = g_records[unit];
	auto& model = *r.model;
	const auto& program = *r.program;
	const uint32 count = r.raw.size();
	if(!r.good || !count || pc != r.pc) return false;
	int32 lowest[3], highest[3];
	uint32 bits = 0;
	bool same = true;
	for(int a = 0; a < 3; a++) lowest[a] = highest[a] = r.raw[0].position[a];
	for(const auto& raw : r.raw)
	{
		for(int a = 0; a < 3; a++) lowest[a] = std::min(lowest[a], raw.position[a]), highest[a] = std::max(highest[a], raw.position[a]), bits |= raw.normal[a];
		for(int a = 0; a < 2; a++) if(std::abs(static_cast<int64>(raw.st[a])) > 0x1000000 || raw.second[a] != static_cast<int16>(raw.second[a])) return false;
		if(!program.texture || program.color) for(int a = 0; a < 3; a++) bits |= raw.color[a];
		same &= raw.color[3] == r.raw[0].color[3];
		if(!program.normal && !program.texture) bits |= raw.color[3];
	}
	if(bits > 255 || (program.normal && (!same || r.raw[0].color[3] > 255))) return false;
	model.alpha = r.raw[0].color[3];
	int32 origin[3];
	for(int a = 0; a < 3; a++)
	{
		if(static_cast<int64>(highest[a]) - lowest[a] > 65000 || std::abs(static_cast<int64>(lowest[a])) > 0x1000000) return false;
		origin[a] = lowest[a] + (highest[a] - lowest[a]) / 2;
		model.origin[a] = origin[a];
	}
	model.origin[3] = 0;
	// as one, or in several parts: each from a multiple of 32 on, and never right after the last batch of the one before
	const uint32 sets = program.second ? 2 : 1;
	std::vector<uint32> starts = {0};
	uint32 all = count;
	const auto needs = [sets](uint32 vertices) { return sets == 1 ? vertices : ((vertices + 31) & ~31u) * sets; };
	const bool apart = needs(count) > r.room;
	if(apart)
	{
		all = 0;
		for(auto& batch : model.batches)
		{
			if(all + batch.count - starts.back() > g_sceneArea / sets) all = (all + 32) & ~31u, starts.push_back(all);
			batch.first = all, all += batch.count;
		}
	}
	const uint32 whole = (all + 31) & ~31u;
	model.triangles.assign(whole / 32, 0);
	model.count = needs(all);
	model.planes.assign(whole * 4, 0.0f);
	model.places.assign(whole * 4, 0);
	std::vector<SCENE_VERTEX*> outs = {r.out};
	if(apart)
	{
		outs.clear();
		for(uint32 p = 0; p < starts.size(); p++)
		{
			const uint32 end = p + 1 < starts.size() ? starts[p + 1] : whole;
			outs.push_back(ScenePart(unit, model, starts[p], needs(end - starts[p])));
			if(!outs.back()) return false;
		}
	}
	uint32 part = 0, from = 0; // from: the batch, in raw
	for(auto& batch : model.batches)
	{
		if(part + 1 < starts.size() && starts[part + 1] <= batch.first) part++;
		SCENE_VERTEX* const out = outs[part] - starts[part];
		const uint32 second = program.second ? (part + 1 < starts.size() ? starts[part + 1] : whole) - starts[part] : 0;
		const RAW* const raws = r.raw.data() + from - batch.first;
		from += batch.count;
		int32 low[3] = {32767, 32767, 32767}, high[3] = {-32768, -32768, -32768};
		for(uint32 i = batch.first; i < batch.first + batch.count; i++)
		{
			const auto& raw = raws[i];
			SCENE_VERTEX vertex;
			for(int a = 0; a < 3; a++)
			{
				const int32 at = raw.position[a] - origin[a];
				low[a] = std::min(low[a], at), high[a] = std::max(high[a], at);
				vertex.position[a] = model.places[i * 4 + a] = at;
				vertex.color[a] = program.texture ? 0 : raw.color[a];
			}
			vertex.normalY = raw.normal[1], vertex.normalZ = raw.normal[2];
			vertex.fourth = program.normal ? raw.normal[0] : program.texture ? 0 : raw.color[3];
			vertex.st[0] = raw.st[0], vertex.st[1] = raw.st[1];
			memcpy(&out[i], &vertex, sizeof(vertex));
			if(second)
			{
				vertex.st[0] = raw.second[0], vertex.st[1] = raw.second[1];
				memcpy(&out[second + i], &vertex, sizeof(vertex));
			}
			const bool isFar = raw.st[0] != static_cast<int16>(raw.st[0]) || raw.st[1] != static_cast<int16>(raw.st[1]);
			if(isFar) model.farSt.push_back({i, {raw.st[0], raw.st[1]}});
			if(i < batch.first + 2 || (raw.flags & 0x8000)) continue;
			model.triangles[i / 32] |= 1u << (i % 32);
			if(!model.farSt.empty() && model.farSt.back().vertex + 2 >= i) model.farTriangles.push_back(i);
			// its plane, that the eye is above when it sees the right side
			double p[3][3], n[3];
			for(int k = 0; k < 3; k++) for(int a = 0; a < 3; a++) p[k][a] = raws[i - 2 + k].position[a] - origin[a];
			for(int a = 0; a < 3; a++)
			{
				const int b = (a + 1) % 3, c = (a + 2) % 3;
				n[a] = (p[1][b] - p[0][b]) * (p[2][c] - p[1][c]) - (p[1][c] - p[0][c]) * (p[2][b] - p[1][b]);
			}
			// nothing of it to be seen (not so for three places in a line: these close the gaps between their neighbours)
			if(!memcmp(p[0], p[1], sizeof(p[0])) || !memcmp(p[1], p[2], sizeof(p[0])) || !memcmp(p[0], p[2], sizeof(p[0]))) model.triangles[i / 32] &= ~(1u << (i % 32));
			const double sign = (raw.flags & 2) ? 1 : -1;
			float* plane = &model.planes[(i & ~3u) * 4 + (i & 3)];
			for(int a = 0; a < 3; a++) plane[a * 4] = sign * n[a];
			plane[12] = -sign * (n[0] * p[2][0] + n[1] * p[2][1] + n[2] * p[2][2]);
		}
		for(int a = 0; a < 3; a++) batch.center[a] = (low[a] + high[a]) * 0.5f, batch.half[a] = (high[a] - low[a]) * 0.5f;
	}
	if(model.farTriangles.size() > MOST_CUTS / 2) return false;
	// what the loops would have left
	memcpy(model.leftInteger, s.vi, sizeof(model.leftInteger));
	for(uint32 reg = 1; reg < 32; reg++)
	{
		HOST_MODEL::LEFT left = {reg};
		vst1q_u32(left.mask, vmvnq_u32(vceqq_u32(vreinterpretq_u32_f32(s.vf[reg]), vreinterpretq_u32_f32(r.s.vf[reg]))));
		vst1q_u32(left.value, vreinterpretq_u32_f32(s.vf[reg]));
		if(left.mask[0] | left.mask[1] | left.mask[2] | left.mask[3]) model.left.push_back(left);
	}
	return true;
}
