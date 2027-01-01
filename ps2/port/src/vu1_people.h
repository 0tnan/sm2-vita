// The people in the streets by the GPU, from models kept in its memory (vu1_people.cpp).
#pragma once
#include "vu1_scene.h"

enum
{
	PEOPLE_START = 0x1720, // the first run; the others start at 17A0, or 17D0
	PEOPLE_BONE = 0x343,   // where the bones are, four quadwords each
	PEOPLE_MOST = 22,      // of them
};

// What the program of the GPU does with a vertex, see GS_PEOPLE_VS. SCENE_VERTEX: color[0] is the first quadword of its bone
static inline SCENE_POINT PeoplePoint(const SCENE_VERTEX& v, const float (*k)[4], const float (*bones)[4])
{
	SCENE_POINT o;
	const float(*b)[4] = bones + v.color[0];
	const float p[3] = {v.position[0] * k[0][0], v.position[1] * k[0][0], v.position[2] * k[0][0]};
	const float n[3] = {v.fourth * k[0][1] - 1, v.normalY * k[0][1] - 1, v.normalZ * k[0][1] - 1};
	float P[3], N[3], cl[4], L[4];
	for(int a = 0; a < 3; a++) P[a] = b[0][a] * p[0] + b[1][a] * p[1] + b[2][a] * p[2] + b[3][a], N[a] = b[0][a] * n[0] + b[1][a] * n[1] + b[2][a] * n[2];
	for(int a = 0; a < 4; a++) cl[a] = k[2][a] * P[0] + k[3][a] * P[1] + k[4][a] * P[2] + k[5][a], L[a] = std::max(k[6][a] * N[0] + k[7][a] * N[1] + k[8][a] * N[2], 0.0f);
	for(int a = 0; a < 3; a++) o.color[a] = floorf(std::min(std::max(k[9][a] * L[0] + k[10][a] * L[1] + k[11][a] * L[2] + k[12][a] * L[3] + k[13][a], 0.0f), 255.0f));
	o.color[3] = k[1][3];
	const float q = 1 / cl[3];
	for(int a = 0; a < 2; a++) o.stq[a] = v.st[a] * k[0][2] + k[1][a], o.place[a] = floorf(cl[a] * q * 16);
	o.stq[2] = q, o.w = cl[3];
	o.place[2] = floorf(cl[2] * q * k[0][3]);
	return o;
}

// The model being kept: before each run of the program, with the registers and the memory as they are then. false: it cannot be
void PeopleRecordStart(unsigned unit, HOST_MODEL&, SCENE_VERTEX* out, uint32 room);
bool PeopleRecordRun(unsigned unit, const vu_state&, const uint32* memory, uint32 address);
bool PeopleRecordEnd(unsigned unit);

// Is all of it in the volume that the program cuts at? It has nothing to cut then
bool PeopleAreInside(const HOST_MODEL&, const vu_state&, const uint32* memory);
void PeopleConstants(const vu_state&, float32x4_t* constants);
