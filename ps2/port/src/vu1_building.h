// The buildings by the GPU (vu1_building.cpp).
#pragma once
#include "vu1_scene.h"

struct BUILDING_VERTEX
{
	float place[3], st[2];
	uint8 face, depth, plain, unused; // of the building; of the depth, in two hundredths; 1: a colour that depends on nothing
};
struct BUILDING_PART // quads with the same texture
{
	uint16 first, count;
	uint8 texture; // quadword of its registers
	bool mirror, base; // for GS_MIRROR_VS; at the bottom, where other faces are hidden
};
struct BUILDING
{
	enum { KEY = 60, PARTS = 14, MOST_QUADS = 512 };
	uint32 words = 0, key[KEY]; // all that its shape comes from
	const BUILDING_VERTEX* vertices = nullptr;
	uint32 store = 0, lastUse = 0, parts = 0, quads = 0;
	BUILDING_PART part[PARTS];
	std::vector<uint8> faces; // of each quad
	float center[3], half[3];
};
enum
{
	BUILDING_CONSTANTS = 12, // used, of SCENE_CONSTANTS
	MIRROR_CONSTANTS = 13,
	BUILDING_FACES = 4,
};

// What the programs of the GPU do with a vertex, see GS_BUILDING_VS and GS_MIRROR_VS
static inline SCENE_POINT BuildingPoint(const BUILDING_VERTEX& v, const float (*k)[4])
{
	SCENE_POINT o;
	float cl[4];
	for(int a = 0; a < 4; a++) cl[a] = k[0][a] * v.place[0] + k[1][a] * v.place[1] + k[2][a] * v.place[2] + k[3][a];
	const float q = 1 / cl[3], y = v.place[1], low = std::min(y, k[4][3]), high = std::min(std::max(y, k[4][3]), k[5][3]) - k[4][3];
	for(int a = 0; a < 3; a++) o.color[a] = v.plain ? k[11][a] : floorf(std::min(std::max(k[4][a] + k[5][a] * low + k[6][a] * high + k[7 + v.face][a], 0.0f), 255.0f));
	o.color[3] = v.plain ? k[11][3] : k[7 + v.face][3];
	for(int a = 0; a < 2; a++) o.stq[a] = v.st[a], o.place[a] = floorf(cl[a] * q * 16);
	o.stq[2] = q, o.w = cl[3];
	o.place[2] = floorf(cl[2] * q * (v.depth * 0.005f) * 16);
	return o;
}
static inline SCENE_POINT MirrorPoint(const BUILDING_VERTEX& v, const float (*k)[4])
{
	SCENE_POINT o;
	float cl[4], P[3];
	const float* N = k[8 + v.face];
	for(int a = 0; a < 4; a++) cl[a] = k[0][a] * v.place[0] + k[1][a] * v.place[1] + k[2][a] * v.place[2] + k[3][a];
	for(int a = 0; a < 3; a++) P[a] = k[4][a] * v.place[0] + k[5][a] * v.place[1] + k[6][a] * v.place[2] + k[7][a];
	const float size = 1 / sqrtf(P[0] * P[0] + P[1] * P[1] + P[2] * P[2]), twice = (P[0] * N[0] + P[1] * N[1] + P[2] * N[2]) * size * 2, q = 1 / cl[3];
	for(int a = 0; a < 2; a++) o.stq[a] = (P[a] * size - N[a] * twice) * 0.5f + 0.5f, o.place[a] = floorf(cl[a] * q * 16);
	for(int a = 0; a < 4; a++) o.color[a] = k[12][a];
	o.stq[2] = q, o.w = cl[3];
	o.place[2] = floorf(cl[2] * q * k[4][3]);
	return o;
}

// What the shape comes from. false: something that no building has, left to the program
bool BuildingKey(const uint32* memory, uint32 (&key)[BUILDING::KEY], uint32& words);
bool BuildingRead(const uint32* memory, BUILDING&, std::vector<BUILDING_VERTEX>& out);
// How it is seen
struct BUILDING_VIEW
{
	bool near;      // or too far aside: left to the program
	bool away;      // nothing of it is on the screen
	uint32 hidden;  // faces
};
BUILDING_VIEW BuildingLook(const uint32* memory, const BUILDING&);
void BuildingConstants(const uint32* memory, float32x4_t* k); // of the walls
void MirrorConstants(const uint32* memory, float32x4_t* k);
uint32 BuildingFirstPacket(const uint32* memory, uint32* packet); // quadwords
void BuildingTexturePacket(const uint32* memory, uint32 texture, uint32* packet); // five
void BuildingLastPacket(const uint32* memory, uint32* packet); // two
