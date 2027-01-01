// The fixed scenery that the GPU draws from models kept in its memory (vu1_scene.cpp).
#pragma once
#include <algorithm>
#include <cmath>
#include <arm_neon.h>
#include <vector>
#include "ee/HostModel.h"
extern "C"
{
#include "../vu1/vu_rt.h"
}

struct SCENE_VERTEX // the same as CGSHandler::MESH_VERTEX
{
	int16_t position[3]; // from the middle of the model
	uint8 normalY, normalZ;
	int16_t st[2];
	uint8 color[3], fourth; // alpha, or the normal's x
};

enum
{
	SCENE_CONSTANTS = 22, // as MESH_CONSTANTS::COUNT
	SCENE_UNITS = 2,
};

// What the program of the GPU does with a vertex, for whoever has to do it here. k: the constants, see GS_SCENE_VS.
// place: x, y (12.4) and z as the program of VU1 leaves them; color: 0 to 255; stq: before the division
struct SCENE_POINT
{
	float place[3], color[4], stq[3], w;
};
struct CORNER
{
	float place[3], normal[3], st[2], color[4];
};
static inline CORNER Corner(const SCENE_VERTEX& v)
{
	return {{(float)v.position[0], (float)v.position[1], (float)v.position[2]}, {(float)v.fourth, (float)v.normalY, (float)v.normalZ}, {(float)v.st[0], (float)v.st[1]}, {(float)v.color[0], (float)v.color[1], (float)v.color[2], (float)v.fourth}};
}
//--------------------------------------------------------------- the same as GS_SCENE_VS
static inline SCENE_POINT PointAt(const CORNER& v, const float (*k)[4])
{
	SCENE_POINT o;
	float p[3], cl[4], V[3], N[3], n[3];
	for(int a = 0; a < 3; a++) p[a] = (v.place[a] + k[15][a]) * k[0][0], n[a] = v.normal[a] * k[0][2] - 1;
	for(int a = 0; a < 4; a++) cl[a] = k[2][a] * p[0] + k[3][a] * p[1] + k[4][a] * p[2] + k[5][a];
	for(int a = 0; a < 3; a++) V[a] = k[9][a] * p[0] + k[10][a] * p[1] + k[11][a] * p[2] + k[12][a], N[a] = k[9][a] * n[0] + k[10][a] * n[1] + k[11][a] * n[2];
	const float length = 1 / sqrtf(V[0] * V[0] + V[1] * V[1] + V[2] * V[2]);
	const float along = (V[0] * N[0] + V[1] * N[1] + V[2] * N[2]) * length * 2;
	const float q = 1 / cl[3];
	for(int a = 0; a < 2; a++) o.stq[a] = v.st[a] * k[0][1] + k[1][a] + k[6][a] * p[0] + k[7][a] * p[1] + k[8][a] * p[2] + (V[a] * length - N[a] * along) * k[1][2];
	o.stq[2] = q, o.w = cl[3];
	o.place[0] = floorf(cl[0] * q * 16), o.place[1] = floorf(cl[1] * q * 16), o.place[2] = floorf(cl[2] * q * k[0][3]);
	const float up = 0.5f - V[1] * length * 0.5f;
	for(int a = 0; a < 4; a++) o.color[a] = floorf(std::min(std::max(v.color[a] * k[13][a] + k[16][a] * (up * up * up * up), 0.0f), k[1][3])) + k[14][a];
	return o;
}
static inline SCENE_POINT ScenePoint(const SCENE_VERTEX& v, const float (*k)[4]) { return PointAt(Corner(v), k); }

unsigned ScenePrograms();
uint16 SceneStart(unsigned program); // where its first run starts
struct SCENE_CODE
{
	uint16 entry;
	void (*run)(vu_state*, uint32_t*, uint32_t);
};
SCENE_CODE SceneCode(unsigned program, unsigned part); // the programs of table.h that it is made of; run is nullptr after the last one
unsigned SceneLeastVertex(unsigned program);

// The model being kept: called at the start, before each run of the programs (with the memory as it is then) and at the end,
// with the registers that they left. false: it cannot be.
bool SceneRecordStart(unsigned unit, unsigned program, HOST_MODEL&, const vu_state&, SCENE_VERTEX* out, uint32 room);
void SceneRecordRun(unsigned unit, const uint32* memory);
bool SceneRecordEnd(unsigned unit, const vu_state&, uint32 pc);

// false: nothing was drawn, and the registers are as before (some packets that only set the GS up may have been sent)
bool SceneDraw(unsigned unit, unsigned program, vu_state&, uint32* memory, HOST_MODEL&, std::vector<uint32>& seen);

// Given by whoever uses this
void SceneSendState(vu_state&, uint32 address);
void SceneSendPacket(vu_state&, const uint32* packet, uint32 quadwords);
SCENE_VERTEX* ScenePart(unsigned unit, HOST_MODEL&, uint32 first, uint32 count); // one more in model.parts. nullptr: no room now
void SceneSendMesh(vu_state&, uint32 count, const uint32* triangles, const float32x4_t* constants, const SCENE_VERTEX*);
